"""Summarise the observation-building cost of UE Mass evaluation runs.

Since 2026-12-21 `mass_stats.jsonl` carries, per ~1 s window, the encoder in use
(`obs_mode`), how many observation vectors were sent (`obs_builds`), their mean
build time (`obs_us_mean`) and, for the city encoder, the time spent taking the
whole-population snapshot it reads (`city_snapshot_us`). Neither is inside
`policy_us_mean`. This script pools those windows per session and puts them
next to the run's frame numbers (`run_*.json`: fps, p95 frame time, decisions).

Frame numbers are evidence only from rendered runs. The session files do not
record `-nullrhi`; check the suite manifest (`functional_only`) before citing one.

Usage (from `research/`):
    python scripts/summarize_ue_obs_cost.py <session dir> [...] [--out summary.json]
"""
from __future__ import annotations

import argparse
import json
from collections import Counter
from pathlib import Path
from typing import Any


def read_jsonl(path: Path):
    with path.open("r", encoding="utf-8-sig") as handle:
        for line in handle:
            if line.strip():
                yield json.loads(line)


def summarise(session: Path) -> dict[str, Any]:
    out: dict[str, Any] = {"session": session.name}
    runs = sorted(session.glob("run_*.json"))
    if runs:
        run = json.loads(runs[0].read_text(encoding="utf-8-sig"))
        out.update({key: run.get(key) for key in (
            "variant_name", "npc_count", "seed", "complete", "seconds", "frames", "fps",
            "p95_frame_ms", "cpu_pct", "decisions", "sync_decisions", "worker_decisions",
            "inference_failures")})
        if run.get("decisions"):
            out["policy_us_per_decision"] = round(run["policy_us_total"] / run["decisions"], 2)
    builds = 0
    build_us = 0.0
    snapshot_us = 0.0
    windows = 0
    span = [None, None]
    modes: Counter = Counter()
    for path in session.rglob("mass_stats.jsonl"):
        for row in read_jsonl(path):
            if "obs_builds" not in row:
                continue
            windows += 1
            modes[row.get("obs_mode")] += 1
            builds += int(row["obs_builds"])
            build_us += float(row["obs_us_mean"]) * int(row["obs_builds"])
            snapshot_us += float(row.get("city_snapshot_us", 0.0))
            span[0] = row["t"] if span[0] is None else min(span[0], row["t"])
            span[1] = row["t"] if span[1] is None else max(span[1], row["t"])
    if windows:
        seconds = max(1e-9, span[1] - span[0] + 1.0)
        out.update({
            "obs_modes": dict(modes),
            "stat_windows": windows,
            "obs_builds": builds,
            "obs_us_mean": round(build_us / max(1, builds), 3),
            "obs_us_per_second": round(build_us / seconds, 1),
            "city_snapshot_us_per_second": round(snapshot_us / seconds, 1),
        })
        if out.get("fps"):
            out["obs_plus_snapshot_us_per_frame"] = round(
                (build_us + snapshot_us) / seconds / out["fps"], 2)
    else:
        out["note"] = "no obs_builds in mass_stats.jsonl (run predates the cost fields)"
    return out


def main() -> None:
    parser = argparse.ArgumentParser(description=__doc__, formatter_class=argparse.RawDescriptionHelpFormatter)
    parser.add_argument("sessions", type=Path, nargs="+")
    parser.add_argument("--out", type=Path)
    args = parser.parse_args()
    text = json.dumps([summarise(s) for s in args.sessions], indent=2)
    if args.out:
        args.out.parent.mkdir(parents=True, exist_ok=True)
        args.out.write_text(text + "\n", encoding="utf-8")
    print(text)


if __name__ == "__main__":
    main()
