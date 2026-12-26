"""Matched Actor+PCSP / Mass+PCSP scaling benchmark with tracked provenance.

One matrix covers both published scaling questions: the Mass half is the
all-Mass benchmark, and Actor against Mass is the matched comparison.

Runs are strictly sequential (concurrent runs would contaminate each other) and
interleaved, so slow machine drift is not confounded with one path. Before every
run the CPU use of all other processes must be below --max-background for ten
seconds. The same quantity is sampled during the run; a run above
--max-background-during is kept in the manifest as contaminated and repeated.
The measured inputs (INPUTS) must match the commit before and after each run. Raw sessions stay in
Saved/PCSP/Logs; --out receives per_run.csv, summary.csv, environment.json,
manifest.json and raw_sha256.txt.

--resume continues an interrupted matrix in the same --out directory.
"""
import argparse
import csv
import hashlib
import json
from pathlib import Path
import platform
import statistics
import subprocess
import sys
import threading
import time

import psutil

PROJECT = Path(__file__).resolve().parents[1]
REPO = PROJECT.parents[1]
LOGS = PROJECT / "Saved/PCSP/Logs"
MAP = "/Game/PCSP/Maps/Map_PCSPDistrict_Portfolio"
CVARS = "t.IdleWhenNotForeground 0, Slate.bAllowThrottling 0, r.VSync 0, t.MaxFPS 0"
TELEMETRY_CAP_MS = 400.0
INPUTS = ["ue/cnzoi/Source", "ue/cnzoi/Config", "ue/cnzoi/cnzoi.uproject", "ue/cnzoi/Content/PCSP/Data",
          "ue/cnzoi/Content/PCSP/Maps/Map_PCSPDistrict_Portfolio.umap",
          "ue/cnzoi/Content/__ExternalActors__/PCSP/Maps/Map_PCSPDistrict_Portfolio"]

sys.path.insert(0, str(REPO / "research/scripts"))
from analyze_scaling_sweep import WARMUP_SECONDS, _percentile, _summarize_session  # noqa: E402


def matrix(counts, seeds):
    """Interleave the paths and alternate which goes first."""
    cases = []
    for i, seed in enumerate(seeds):
        for j, count in enumerate(counts):
            paths = ["mass", "actor"] if (i + j) % 2 == 0 else ["actor", "mass"]
            cases += [(path, count, seed) for path in paths]
    return cases


def sha256(path):
    digest = hashlib.sha256()
    with open(path, "rb") as handle:
        for block in iter(lambda: handle.read(1 << 20), b""):
            digest.update(block)
    return digest.hexdigest()


def background_cpu(seconds, exclude_pid=None):
    """CPU use of all processes except ours, as a percentage of the machine."""
    def busy():
        t = psutil.cpu_times()
        return t.user + t.system

    def own():
        if exclude_pid is None:
            return 0.0
        try:
            t = psutil.Process(exclude_pid).cpu_times()
            return t.user + t.system
        except psutil.Error:
            return None

    b0, o0, t0 = busy(), own(), time.perf_counter()
    time.sleep(seconds)
    b1, o1, t1 = busy(), own(), time.perf_counter()
    if o0 is None or o1 is None:
        return None
    return max(0.0, 100.0 * ((b1 - b0) - (o1 - o0)) / (t1 - t0) / psutil.cpu_count())


def top_processes(n=5):
    procs = list(psutil.process_iter(["name"]))
    for p in procs:
        try:
            p.cpu_percent()
        except psutil.Error:
            pass
    time.sleep(2)
    usage = []
    for p in procs:
        try:
            if p.pid:
                usage.append((round(p.cpu_percent() / 100, 2), p.info["name"], p.pid))
        except psutil.Error:
            pass
    return sorted(usage, reverse=True)[:n]


def text(command):
    try:
        return subprocess.run(command, capture_output=True, text=True, cwd=REPO, check=False).stdout.strip()
    except OSError as error:
        return f"unavailable: {error}"


def changed_inputs():
    return text(["git", "status", "--porcelain", "--"] + INPUTS).splitlines()


def environment(engine, args):
    build = engine.parents[2] / "Build/Build.version"
    gpu = text(["nvidia-smi", "--query-gpu=name,driver_version,memory.total", "--format=csv,noheader"])
    cpu = text(["powershell", "-NoProfile", "-Command", "(Get-CimInstance Win32_Processor).Name"])
    dll = PROJECT / "Binaries/Win64/UnrealEditor-cnzoi.dll"
    return {
        "os": platform.platform(), "cpu": cpu, "logical_cores": psutil.cpu_count(),
        "ram_gb": round(psutil.virtual_memory().total / 2**30, 1), "gpu": gpu,
        "power_plan": text(["powercfg", "/getactivescheme"]).split("(")[0].split(":")[-1].strip(),
        "engine": json.loads(build.read_text(encoding="utf-8")),
        "build": "cnzoiEditor Win64 Development, UnrealEditor.exe -game",
        "module_sha256": sha256(dll),
        "model_sha256": {p.name: sha256(p) for p in sorted((PROJECT / "Content/PCSP").rglob("*.onnx"))},
        "commit": text(["git", "rev-parse", "HEAD"]),
        "measured_inputs_match_commit": INPUTS,
        "other_uncommitted_paths": len(text(["git", "status", "--porcelain"]).splitlines()),
        "map": MAP, "resolution": f"{args.width}x{args.height}", "window": "visible",
        "camera": "default player start view, not moved", "cvars": args.cvars,
        "duration_s": args.seconds, "warmup_s": 5, "max_background_pct": args.max_background,
        "max_background_during_pct": args.max_background_during,
    }


def wall_clock(session):
    """Mean frame cost from the wall-clock CSV, which has no 400 ms cap."""
    rows = []
    for path in session.glob("mode_performance_*.csv"):
        with open(path, encoding="utf-8-sig") as handle:
            rows += list(csv.DictReader(handle))
    frames = sum(int(r["frames"]) for r in rows)
    seconds = sum(float(r["window_s"]) for r in rows)
    return {
        "wall_frame_ms": round(1000 * seconds / frames, 3) if frames else None,
        "process_cpu_pct": round(statistics.mean(float(r["process_cpu_pct"]) for r in rows), 2) if rows else None,
        "npc_count_min": min((int(r["npc_count"]) for r in rows), default=None),
        "npc_count_max": max((int(r["npc_count"]) for r in rows), default=None),
    }


def wall_percentiles(session):
    """Percentiles over every frame after warm-up, from the unclamped wall_ms arrays."""
    frames = []
    with open(session / "frame_stats.jsonl", encoding="utf-8") as handle:
        for line in handle:
            row = json.loads(line)
            if row["t"] >= WARMUP_SECONDS:
                frames += row["wall_ms"]
    frames.sort()
    return {"wall_frames": len(frames),
            **{f"wall_p{q}_ms": _percentile(frames, q / 100) for q in (50, 95, 99)}}


def hash_session(session):
    """One line per telemetry file; per-agent logs are folded into one digest."""
    lines, agents = [], hashlib.sha256()
    n_agents = 0
    for path in sorted(p for p in session.rglob("*") if p.is_file()):
        name = path.relative_to(session).as_posix()
        if name.startswith("agent_p"):
            agents.update(f"{sha256(path)}  {name}\n".encode())
            n_agents += 1
        else:
            lines.append(f"{sha256(path)}  {session.name}/{name}")
    if n_agents:
        lines.append(f"{agents.hexdigest()}  {session.name}/agent_p*.jsonl "
                     f"(sha256 of the sorted 'sha256  name' lines of {n_agents} files)")
    return lines


def run_case(engine, args, path, count, seed):
    actors, mass = (count, 0) if path == "actor" else (0, count)
    command = [str(engine), str(PROJECT / "cnzoi.uproject"), MAP, "-game", "-WINDOWED",
               f"-ResX={args.width}", f"-ResY={args.height}", "-Unattended", "-NoSplash", "-NoSound",
               f"-PCSP_AgentCount={actors}", f"-PCSP_MassEntityCount={mass}",
               f"-PCSP_SpawnSeed={seed}", f"-PCSP_RunDurationSeconds={args.seconds}",
               f"-ExecCmds={args.cvars}"]
    entry = {"path": path, "npcs": count, "seed": seed, "command": command}
    deadline = time.time() + args.wait
    waiting = False
    while True:
        idle = background_cpu(10)
        if idle <= args.max_background:
            break
        if not waiting:
            print(f"Waiting for an idle machine, background CPU {idle:.0f}%", flush=True)
            waiting = True
        if time.time() > deadline:
            raise SystemExit(f"Background CPU is {idle:.0f}% (limit {args.max_background}%). "
                             f"Busiest (cores, name, pid): {top_processes()}. Free the machine and use --resume.")
    if changed_inputs():
        raise SystemExit(f"Measured inputs differ from the commit: {changed_inputs()[:5]}")
    entry["background_before_pct"] = round(idle, 1)
    before = {p.name for p in LOGS.iterdir()} if LOGS.exists() else set()
    started = time.time()
    proc = subprocess.Popen(command, cwd=PROJECT)
    samples = []

    def sample():
        while proc.poll() is None:
            value = background_cpu(5, proc.pid)
            if value is not None and proc.poll() is None:
                samples.append(value)

    sampler = threading.Thread(target=sample, daemon=True)
    sampler.start()
    try:
        entry["exit_code"] = proc.wait(timeout=args.seconds + args.grace)
    except subprocess.TimeoutExpired:
        proc.kill()
        proc.wait()
        entry["exit_code"] = "killed by watchdog"
    sampler.join(10)
    entry["elapsed_s"] = round(time.time() - started, 1)
    entry["background_during_pct"] = round(statistics.mean(samples), 1) if samples else None
    new = sorted({p.name for p in LOGS.iterdir()} - before)
    entry["session"] = new[0] if len(new) == 1 else None
    if changed_inputs():
        raise SystemExit(f"Measured inputs changed during the run: {changed_inputs()[:5]}")
    entry["contaminated"] = not samples or statistics.mean(samples) > args.max_background_during
    entry["completed"] = entry["exit_code"] == 0 and len(new) == 1
    entry["passed"] = entry["completed"] and not entry["contaminated"]
    return entry


def row_for(entry):
    session = LOGS / entry["session"]
    s, w = _summarize_session(session), wall_clock(session)
    mass = entry["path"] == "mass"
    p95 = s["frame_ms"]["p95_of_p95"]
    return {
        "path": entry["path"], "npcs": entry["npcs"], "seed": entry["seed"], "session": entry["session"],
        "frame_windows": s["frame_ms"]["n"], "frame_ms_mean": s["frame_ms"]["mean"], "frame_ms_window_p95": p95,
        "p95_at_cap": p95 is not None and p95 >= TELEMETRY_CAP_MS - 0.5, **w,
        **wall_percentiles(session),
        "arrivals_per_npc_min": s["mass"]["arrivals_per_entity_min"] if mass else None,
        "mass_policy_us_mean": s["mass"]["policy_us_mean"] if mass else None,
        "background_before_pct": entry["background_before_pct"],
        "background_during_pct": entry["background_during_pct"],
    }


def write_csv(path, rows):
    with open(path, "w", newline="", encoding="utf-8") as handle:
        writer = csv.DictWriter(handle, fieldnames=list(rows[0]))
        writer.writeheader()
        writer.writerows(rows)


def summarize(rows):
    out = []
    metrics = ["frame_ms_mean", "wall_frame_ms", "wall_p50_ms", "wall_p95_ms", "wall_p99_ms", "frame_ms_window_p95", "arrivals_per_npc_min",
               "mass_policy_us_mean", "background_during_pct"]
    for path, npcs in sorted({(r["path"], r["npcs"]) for r in rows}):
        group = [r for r in rows if (r["path"], r["npcs"]) == (path, npcs)]
        line = {"path": path, "npcs": npcs, "seeds": len(group)}
        for metric in metrics:
            values = [r[metric] for r in group if r[metric] is not None]
            line[metric] = round(statistics.mean(values), 3) if values else None
            line[metric + "_sd"] = round(statistics.pstdev(values), 3) if values else None
        line["p95_at_cap_runs"] = sum(r["p95_at_cap"] for r in group)
        out.append(line)
    return out


def main():
    parser = argparse.ArgumentParser(description=__doc__, formatter_class=argparse.RawDescriptionHelpFormatter)
    parser.add_argument("--out", type=Path, required=True)
    parser.add_argument("--counts", type=int, nargs="+", default=[128, 256, 512, 1024])
    parser.add_argument("--seeds", type=int, nargs="+", default=[0, 1, 2])
    parser.add_argument("--paths", nargs="+", choices=["actor", "mass"], default=["actor", "mass"])
    parser.add_argument("--seconds", type=int, default=60)
    parser.add_argument("--width", type=int, default=800)
    parser.add_argument("--height", type=int, default=450)
    parser.add_argument("--engine", type=Path, default=Path("E:/UE/UE_5.9/Engine/Binaries/Win64/UnrealEditor.exe"))
    parser.add_argument("--max-background", type=float, default=12.0, help="Percent of the whole machine")
    parser.add_argument("--max-background-during", type=float, default=20.0,
                        help="Looser than --max-background: includes kernel and compositor work for the game")
    parser.add_argument("--attempts", type=int, default=3, help="Tries per case when contaminated")
    parser.add_argument("--wait", type=float, default=60, help="Seconds to wait for the machine to become idle")
    parser.add_argument("--grace", type=float, default=120, help="Watchdog seconds beyond --seconds")
    parser.add_argument("--resume", action="store_true")
    parser.add_argument("--extra-cvars", help="Appended to CVARS, e.g. 'pcsp.AsyncSpatialQueries 1'")
    args = parser.parse_args()
    args.cvars = f"{CVARS}, {args.extra_cvars}" if args.extra_cvars else CVARS

    out = args.out.resolve()
    manifest_path = out / "manifest.json"
    if manifest_path.exists() and not args.resume:
        parser.error(f"{manifest_path} exists; use --resume or another --out")
    out.mkdir(parents=True, exist_ok=True)
    env = environment(args.engine, args)
    env_path = out / "environment.json"
    if args.resume and env_path.exists():
        old = json.loads(env_path.read_text(encoding="utf-8"))
        changed = [k for k in env if k not in ("other_uncommitted_paths", "commit") and env[k] != old.get(k)]
        if changed:
            parser.error(f"Cannot resume, environment changed: {changed}")
    else:
        env_path.write_text(json.dumps(env, indent=2) + "\n", encoding="utf-8")
    manifest = json.loads(manifest_path.read_text(encoding="utf-8")) if manifest_path.exists() else []
    done = {(e["path"], e["npcs"], e["seed"]) for e in manifest if e["passed"]}
    cases = [c for c in matrix(args.counts, args.seeds) if c[0] in args.paths]
    for index, case in enumerate(cases, 1):
        if case in done:
            continue
        for _ in range(args.attempts):
            entry = run_case(args.engine, args, *case)
            manifest.append(entry)
            manifest_path.write_text(json.dumps(manifest, indent=2) + "\n", encoding="utf-8")
            print(f"[{index}/{len(cases)}] {case} exit={entry['exit_code']} {entry['elapsed_s']}s "
                  f"bg={entry['background_before_pct']}/{entry['background_during_pct']}% {entry['session']}"
                  f"{' CONTAMINATED' if entry['contaminated'] else ''}", flush=True)
            if entry["passed"] or not entry["completed"]:
                break
        if not entry["passed"]:
            raise SystemExit("Run failed or stayed contaminated; inspect the manifest, then use --resume")

    passed = [e for e in manifest if e["passed"]]
    rows = sorted((row_for(e) for e in passed), key=lambda r: (r["path"], r["npcs"], r["seed"]))
    write_csv(out / "per_run.csv", rows)
    write_csv(out / "summary.csv", summarize(rows))
    lines = [line for e in passed for line in hash_session(LOGS / e["session"])]
    (out / "raw_sha256.txt").write_text("\n".join(lines) + "\n", encoding="utf-8")
    print((out / "summary.csv").read_text(encoding="utf-8"))


if __name__ == "__main__":
    main()
