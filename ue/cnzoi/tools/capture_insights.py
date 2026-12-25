"""Record Actor and Mass runs with Unreal Insights and screenshot its UI.

These runs explain where frame time goes. They are not frame-cost measurements:
tracing adds overhead that grows with the number of events, so quote
run_scaling_benchmark.py for milliseconds.

For each path this writes, to --out: an overview PNG, several single-frame PNGs,
the timer statistics CSV and a line in manifest.json. The .utrace files are large
and stay in Saved/Profiling/<out name>. The Insights window is driven with posted
messages and PrintWindow, so it needs a desktop session but no mouse or focus.

--after-pid waits for another process (the scaling benchmark) to end first, and
--require then has to exist, otherwise nothing is recorded.
"""
import argparse
import ctypes
from ctypes import wintypes
import json
from pathlib import Path
import shutil
import subprocess
import sys
import threading
import time

import psutil
from PIL import Image

sys.path.insert(0, str(Path(__file__).resolve().parent))
from run_scaling_benchmark import CVARS, MAP, PROJECT, background_cpu, sha256, text, top_processes  # noqa: E402

WIDTH, HEIGHT = 1900, 1030
FRAMES_Y, FRAMES_RIGHT = 245, 1230  # the Frames panel in a WIDTH x HEIGHT Insights window
user32, gdi32 = ctypes.windll.user32, ctypes.windll.gdi32
for function, result, arguments in (
        (user32.GetWindowDC, wintypes.HDC, [wintypes.HWND]),
        (user32.ReleaseDC, ctypes.c_int, [wintypes.HWND, wintypes.HDC]),
        (user32.PrintWindow, wintypes.BOOL, [wintypes.HWND, wintypes.HDC, wintypes.UINT]),
        (user32.PostMessageW, wintypes.BOOL, [wintypes.HWND, wintypes.UINT, wintypes.WPARAM, wintypes.LPARAM]),
        (user32.MoveWindow, wintypes.BOOL, [wintypes.HWND] + [ctypes.c_int] * 4 + [wintypes.BOOL]),
        (user32.ShowWindow, wintypes.BOOL, [wintypes.HWND, ctypes.c_int]),
        (user32.GetWindowThreadProcessId, wintypes.DWORD, [wintypes.HWND, ctypes.POINTER(wintypes.DWORD)]),
        (user32.IsWindowVisible, wintypes.BOOL, [wintypes.HWND]),
        (user32.GetWindowTextLengthW, ctypes.c_int, [wintypes.HWND]),
        (gdi32.CreateCompatibleDC, wintypes.HDC, [wintypes.HDC]),
        (gdi32.CreateCompatibleBitmap, wintypes.HBITMAP, [wintypes.HDC, ctypes.c_int, ctypes.c_int]),
        (gdi32.SelectObject, wintypes.HGDIOBJ, [wintypes.HDC, wintypes.HGDIOBJ]),
        (gdi32.GetDIBits, ctypes.c_int, [wintypes.HDC, wintypes.HBITMAP, wintypes.UINT, wintypes.UINT,
                                         ctypes.c_void_p, ctypes.c_void_p, wintypes.UINT]),
        (gdi32.DeleteObject, wintypes.BOOL, [wintypes.HGDIOBJ]),
        (gdi32.DeleteDC, wintypes.BOOL, [wintypes.HDC])):
    function.restype, function.argtypes = result, arguments


def find_window(pid):
    found = []

    @ctypes.WINFUNCTYPE(wintypes.BOOL, wintypes.HWND, wintypes.LPARAM)
    def visit(hwnd, _):
        owner = wintypes.DWORD()
        user32.GetWindowThreadProcessId(hwnd, ctypes.byref(owner))
        if owner.value == pid and user32.IsWindowVisible(hwnd) and user32.GetWindowTextLengthW(hwnd):
            found.append(hwnd)
        return True

    user32.EnumWindows(visit, 0)
    return found[0] if found else None


def grab(hwnd):
    window_dc = user32.GetWindowDC(hwnd)
    memory_dc = gdi32.CreateCompatibleDC(window_dc)
    bitmap = gdi32.CreateCompatibleBitmap(window_dc, WIDTH, HEIGHT)
    gdi32.SelectObject(memory_dc, bitmap)
    user32.PrintWindow(hwnd, memory_dc, 2)
    header = (ctypes.c_uint32 * 10)(40, WIDTH, ctypes.c_uint32(-HEIGHT).value, 1 | (32 << 16))
    pixels = ctypes.create_string_buffer(WIDTH * HEIGHT * 4)
    gdi32.GetDIBits(memory_dc, bitmap, 0, HEIGHT, pixels, header, 0)
    gdi32.DeleteObject(bitmap)
    gdi32.DeleteDC(memory_dc)
    user32.ReleaseDC(hwnd, window_dc)
    return Image.frombuffer("RGB", (WIDTH, HEIGHT), pixels, "raw", "BGRX", 0, 1).copy()


def click(hwnd, x, y):
    where = (y << 16) | x
    for message, button in ((0x200, 0), (0x201, 1), (0x202, 0)):
        user32.PostMessageW(hwnd, message, button, where)
        time.sleep(0.3)


def key(hwnd, letter):
    data = (user32.MapVirtualKeyW(ord(letter), 0) << 16) | 1
    user32.PostMessageW(hwnd, 0x100, ord(letter), data)
    time.sleep(0.1)
    user32.PostMessageW(hwnd, 0x101, ord(letter), data | 0xC0000000)
    time.sleep(0.9)


def frames_extent(image):
    """Right edge of the recorded frames: beyond it the panel has a dark red tint.

    Frames over 100 ms fill the panel with bright pink, so brightness matters too.
    """
    for x in range(FRAMES_RIGHT - 10, 10, -1):  # skip the panel border
        r, g, _ = image.getpixel((x, 140))
        if r > 140 or r - g < 7:
            return x
    raise RuntimeError("No frames visible in the Insights window")


def is_zoomed(image, frame_x):
    """The frame at frame_x is selected and spans most of the timing view.

    The Frames panel then has a white bracket at the frame, and the ruler is blue.
    """
    columns = [image.getpixel((x, 306)) for x in range(150, 1100, 50)]
    blue = sum(b - r > 40 for r, _, b in columns) > 0.8 * len(columns)
    bracket = any(min(image.getpixel((x, y))) > 240
                  for x in range(max(3, frame_x - 25), frame_x + 25) for y in range(111, 116))
    return blue and bracket


def gpu_hidden(image):
    """The game thread is the top track; its first row is the pink FEngineLoop::Tick."""
    columns = [image.getpixel((x, 356)) for x in range(150, 1100, 50)]
    return sum(r > 150 and r - g > 50 and b > 100 for r, g, b in columns) > 0.8 * len(columns)


def gpu_timers_shown(image):
    """The blue GPU filter button of the Timers panel is on."""
    r, _, b = image.getpixel((1791, 146))
    return b - r > 100


def until(hwnd, action, check, tries=8):
    """Posted input can be lost while Insights is busy, so check the picture and retry."""
    for _ in range(tries):
        if check(image := grab(hwnd)):
            return image
        action()
        time.sleep(3)
    image = grab(hwnd)
    if not check(image):
        raise RuntimeError("Insights did not react to input")
    return image


def screenshots(insights, trace, out, stem, load_seconds):
    process = subprocess.Popen([str(insights), f"-OpenTraceFile={trace}"])
    try:
        deadline = time.time() + 60
        while not (hwnd := find_window(process.pid)):
            if time.time() > deadline:
                raise RuntimeError("Insights window did not open")
            time.sleep(1)
        time.sleep(load_seconds)
        hwnd = find_window(process.pid)
        user32.ShowWindow(hwnd, 9)
        user32.MoveWindow(hwnd, 0, 0, WIDTH, HEIGHT, True)
        time.sleep(4)
        overview = grab(hwnd)
        overview.save(out / f"{stem}_overview.png")
        extent, names = frames_extent(overview), [f"{stem}_overview.png"]
        for index, share in enumerate((0.45, 0.6, 0.75, 0.9)):
            x = int(extent * share)

            def select():
                click(hwnd, x, FRAMES_Y)
                key(hwnd, "F")  # zoom to the selected frame

            select()
            time.sleep(3)
            until(hwnd, select, lambda image: is_zoomed(image, x))
            until(hwnd, lambda: key(hwnd, "Y"), gpu_hidden)  # hide the GPU tracks
            until(hwnd, lambda: click(hwnd, 1804, 153), lambda image: not gpu_timers_shown(image))
            time.sleep(3)
            image = grab(hwnd)
            names.append(f"{stem}_frame{index + 1}.png")
            image.save(out / names[-1])
        # Insights saves both toggles, so put the defaults back.
        until(hwnd, lambda: click(hwnd, 1804, 153), gpu_timers_shown)
        until(hwnd, lambda: key(hwnd, "Y"), lambda image: not gpu_hidden(image))
        time.sleep(2)
        return names
    finally:
        process.kill()
        process.wait()


def wait_idle(args):
    deadline = time.time() + args.wait
    while (load := background_cpu(10)) > args.max_background:
        if time.time() > deadline:
            raise SystemExit(f"Background CPU is {load:.0f}%. Busiest: {top_processes()}")
    return round(load, 1)


def record(args, path, seconds, trace):
    actors, mass = (args.npcs, 0) if path == "actor" else (0, args.npcs)
    command = [str(args.engine / "UnrealEditor.exe"), str(PROJECT / "cnzoi.uproject"), MAP, "-game", "-WINDOWED",
               "-ResX=800", "-ResY=450", "-Unattended", "-NoSplash", "-NoSound", f"-PCSP_AgentCount={actors}",
               f"-PCSP_MassEntityCount={mass}", f"-PCSP_SpawnSeed={args.seed}",
               f"-PCSP_RunDurationSeconds={seconds}", f"-trace={args.channels}", f"-tracefile={trace}",
               f"-ExecCmds={CVARS}"]
    before = wait_idle(args)
    process = subprocess.Popen(command, cwd=PROJECT)
    samples = []

    def sample():
        while process.poll() is None:
            value = background_cpu(5, process.pid)
            if value is not None and process.poll() is None:
                samples.append(value)

    sampler = threading.Thread(target=sample, daemon=True)
    sampler.start()
    try:
        code = process.wait(timeout=seconds + 180)
    except subprocess.TimeoutExpired:
        process.kill()
        process.wait()
        code = "killed by watchdog"
    sampler.join(10)
    if code != 0 or not trace.exists():
        raise SystemExit(f"{path} trace run failed: exit {code}")
    return {"path": path, "npcs": args.npcs, "seed": args.seed, "seconds": seconds, "command": command,
            "background_before_pct": before,
            "background_during_pct": round(sum(samples) / len(samples), 1) if samples else None,
            "trace": str(trace), "trace_mb": round(trace.stat().st_size / 2**20, 1), "trace_sha256": sha256(trace)}


def main():
    parser = argparse.ArgumentParser(description=__doc__, formatter_class=argparse.RawDescriptionHelpFormatter)
    parser.add_argument("--out", type=Path, required=True)
    parser.add_argument("--npcs", type=int, default=1024)
    parser.add_argument("--seed", type=int, default=0)
    parser.add_argument("--paths", nargs="+", choices=["actor", "mass"], default=["mass", "actor"])
    parser.add_argument("--mass-seconds", type=int, default=15, help="Short, so one pixel is about one frame")
    parser.add_argument("--actor-seconds", type=int, default=60)
    parser.add_argument("--channels", default="cpu,gpu,frame,bookmark,task")
    parser.add_argument("--load-seconds", type=float, default=25, help="Time for Insights to analyse a trace")
    parser.add_argument("--engine", type=Path, default=Path("E:/UE/UE_5.9/Engine/Binaries/Win64"))
    parser.add_argument("--max-background", type=float, default=12.0)
    parser.add_argument("--wait", type=float, default=60)
    parser.add_argument("--after-pid", type=int)
    parser.add_argument("--require", type=Path)
    parser.add_argument("--screenshots-only", action="store_true", help="Redo the PNGs from the existing traces")
    args = parser.parse_args()

    user32.SetProcessDPIAware()
    if args.after_pid and psutil.pid_exists(args.after_pid):
        print(f"Waiting for process {args.after_pid}", flush=True)
        psutil.Process(args.after_pid).wait()
    if args.require and not args.require.exists():
        raise SystemExit(f"{args.require} is missing: the earlier job did not finish, nothing recorded")
    out = args.out.resolve()
    traces = PROJECT / "Saved/Profiling" / out.name
    for folder in (out, traces):
        folder.mkdir(parents=True, exist_ok=True)
    manifest = []
    for path in args.paths:
        stem = f"{path}_{args.npcs}"
        trace = traces / f"{stem}.utrace"
        if args.screenshots_only:
            print(screenshots(args.engine / "UnrealInsights.exe", trace, out, stem, args.load_seconds), flush=True)
            continue
        if trace.exists():
            raise SystemExit(f"{trace} exists; use another --out")
        entry = record(args, path, args.mass_seconds if path == "mass" else args.actor_seconds, trace)
        entry["commit"] = text(["git", "rev-parse", "HEAD"])
        print(f"{stem}: {entry['trace_mb']} MB, background {entry['background_before_pct']}/"
              f"{entry['background_during_pct']}%", flush=True)
        entry["screenshots"] = screenshots(args.engine / "UnrealInsights.exe", trace, out, stem, args.load_seconds)
        subprocess.run(["powershell", "-NoProfile", "-ExecutionPolicy", "Bypass", "-File",
                        str(PROJECT / "tools/export_insights_stats.ps1"), "-TracePath", str(trace),
                        "-InsightsExe", str(args.engine / "UnrealInsights.exe")], check=True)
        shutil.copy(traces / f"{stem}_timer_stats.csv", out)
        manifest.append(entry)
        (out / "manifest.json").write_text(json.dumps(manifest, indent=2) + "\n", encoding="utf-8")
        print(f"{stem}: {entry['screenshots']}", flush=True)


if __name__ == "__main__":
    main()
