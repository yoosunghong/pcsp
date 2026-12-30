"""Check a completed 1,024-person -PCSP_CanalSmoke run in the Visual map."""
import array
import re
import wave
from pathlib import Path
import sys

saved = Path(__file__).resolve().parents[1] / "Saved"
log = Path(sys.argv[1]) if len(sys.argv)>1 else saved/"Logs/CanalGame.log"
text = log.read_text(encoding="utf-8", errors="replace")
if "PCSP_CanalSmoke" not in text or "LogExit: Exiting." not in text:
    raise SystemExit("Expected the complete game smoke log")
for line in text.splitlines():
    if any(s in line for s in ("Error:", "Fatal error", "Ensure condition failed", "Failed to compile Material")):
        raise SystemExit(line)
counts = re.search(r"instanced bodies=(\d+) active_groups=(\d+) close_rigs=(\d+)", text)
if not counts:
    raise SystemExit("Missing representation counts")
instances, groups, rigs = map(int, counts.groups())
if instances + rigs != 1024 or not 0 < groups <= 4 or not 0 < rigs <= 18:
    raise SystemExit(counts.group())
speed = re.search(r"CanalSmoke moving speed=([\d.]+)", text)
if not speed or float(speed.group(1)) <= 0:
    raise SystemExit("No street movement")
run = re.search(r"CanalSmoke sprint=([\d.]+)", text)
if not run or float(run.group(1)) < 2 * float(speed.group(1)):
    raise SystemExit("Shift did not reach running speed")
if "CanalSmoke airborne=1" not in text or "CanalSmoke landed=1" not in text:
    raise SystemExit("Expected a jump followed by a stationary landing")
for key in "ADS":
    if f"CanalSmoke direction={key} aligned=1" not in text:
        raise SystemExit(f"Incorrect camera-relative direction for {key}")
if not re.search(r"Victoria sky: sun=1 fill=1 fog=1 fixtures=[1-9]\d* field=1", text):
    raise SystemExit("Missing Victoria lighting, lamps or precipitation mesh")
if "PCSP_AudioSmoke" in text:
    for event in ("bed=SW_Rain", "bed=SW_Crowd", "cue=Walk", "cue=Run", "cue=Cloth", "cue=Jump", "cue=Land",
                  "bed=SW_Canal", "cue=Splash", "bed=SW_Wind", "cue=Snow", "citizen=", "interface=Select", "interface=Click", "interface=Page"):
        if "CanalAudio " + event not in text:
            raise SystemExit("Missing audio event " + event)
    jump = text.index("CanalAudio cue=Jump")
    landing = text.index("CanalAudio cue=Land", jump)
    if re.search(r"CanalAudio cue=(Walk|Run|Cloth|Snow|Splash)", text[jump:landing]):
        raise SystemExit("Footstep fired in mid-air")
    mix = saved/"BouncedWavFiles/CanalMix.wav"
    if mix.stat().st_mtime < (saved/"Canal/Jump.png").stat().st_mtime:
        raise SystemExit("Stale mix")
    with wave.open(str(mix)) as wav:
        if wav.getsampwidth() != 2 or wav.getnframes() < 6 * wav.getframerate():
            raise SystemExit("Expected at least six seconds of PCM16 mixer output")
        samples = array.array("h", wav.readframes(wav.getnframes()))
    peak = max(map(abs, samples)) / 32768
    if not .01 < peak < .999:
        raise SystemExit(f"Quiet or clipped mixer output, peak={peak:.3f}")
    print(f"PASS | Canal mixer peak={peak:.3f}, rain, crowd, footsteps, clothing, jump and landing")
# Pair each screenshot with its last applied preset, including the return to Auto.
expected = [("Frame1", 1, 1), ("Frame3", 2, 2), ("Jump", 2, 2), ("Frame5", 3, 3), ("Backstep", 3, 3)]
study = "PCSP_WeatherStudy" in text
if study:
    expected += [("DaySnow", 0, 3), ("ClearDawn", 1, 1),
                 ("ClearSunset", 2, 1), ("ClearNight", 3, 1)]
expected.append(("Frame7", 0, 0))
if f"street=1 time=3 weather={1 if study else 3} hud=1" not in text or "CanalSmoke follow=1" not in text:
    raise SystemExit("Missing street HUD or citizen follow")
presets = {}
active = None
for line in text.splitlines():
    if match := re.search(r"Canal: time=(\d+) weather=(\d+)", line):
        active = tuple(map(int, match.groups()))
    if match := re.search(r'Tracing Screenshot "([^"]+)"', line):
        presets[match[1]] = active
for frame, time, weather in expected:
    shot = saved/"Canal"/f"{frame}.png"
    if presets.get(frame) != (time, weather) or not shot.is_file() or shot.stat().st_size < 4096:
        raise SystemExit(f"Missing or mismatched capture {shot}, preset={presets.get(frame)}")
print(f"PASS | {instances} instanced + {rigs} rigs | walk {speed.group(1)} sprint {run.group(1)} jump landed | {len(expected)} captures | returned to follow")
