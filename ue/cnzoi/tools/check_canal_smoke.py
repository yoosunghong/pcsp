"""Check a completed 1,024-person -PCSP_CanalSmoke run in the Visual map."""
import re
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
if instances + rigs != 1024 or not 0 < groups <= 6 or not 0 < rigs <= 18:
    raise SystemExit(counts.group())
speed = re.search(r"CanalSmoke moving speed=([\d.]+)", text)
if not speed or float(speed.group(1)) <= 0:
    raise SystemExit("No street movement")
for event in ("time=1 weather=1","time=2 weather=2","time=3 weather=3",
              "street=1 time=3 weather=3 hud=1","time=0 weather=0","CanalSmoke follow=1"):
    if event not in text:
        raise SystemExit("Missing "+event)
for frame in (1,3,5,7):
    shot = saved/"Canal"/f"Frame{frame}.png"
    if f'Tracing Screenshot "{shot.stem}"' not in text or shot.stat().st_size < 4096:
        raise SystemExit("Missing capture "+str(shot))
print(f"PASS | {instances} instanced + {rigs} rigs | speed {speed.group(1)} | 4 captures | returned to follow")
