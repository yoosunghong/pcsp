"""Check the observation vectors a UE session wrote to its trajectory logs.

Since 2026-12-20 the UE runtime writes the 33-float vector it gave the policy
into every Actor decision row (`agent_*.jsonl`) and every sampled Mass decision
row (`mass_trajectories.jsonl`) as `"obs"`, with `"obs_mode"` naming the encoder
(`legacy_actor`, `legacy_mass`). Mass rows also carry `"obs_t"`, the time the
vector was built.

This script answers one question: is the logged vector really the one the policy
used?  It checks, per row,

  * shape, finiteness and the expected `obs_mode`;
  * the slots that can be recomputed from other fields of the same row
    (needs, time of day, and for Mass the district-normalised position);
  * for Actor rows, which also log the logits, that pushing the logged vector
    and the row's persona through the exported ONNX model reproduces them.

It does not judge whether the vector matches the v3 training contract; that is
`compare_obs_contract_ue.py`.

Usage (from `research/`):
    python scripts/check_ue_logged_observations.py <session dir> [<session dir> ...]
A session dir is searched recursively for the two kinds of log file.
"""
from __future__ import annotations

import argparse
import json
import math
import sys
from pathlib import Path
from typing import Any, Iterable

import numpy as np

ROOT = Path(__file__).resolve().parents[1]
sys.path.insert(0, str(ROOT))

from scripts.build_obs_contract_fixture import (  # noqa: E402
    UE_ONNX,
    UE_TABLE,
    onnx_logits,
    onnx_session,
)
from src.eval.obs_contract import PersonaTable  # noqa: E402

OBS_DIM = 33
DAY_SECONDS = 600.0
# Other row fields are rounded when written: needs to 3 (Actor) or 4 (Mass)
# decimals, times to 3, positions to 1, logits to 4.
ACTOR_NEEDS_TOL = 5.1e-4
MASS_NEEDS_TOL = 5.1e-5
TIME_SLOT_TOL = 0.00051 / DAY_SECONDS + 1e-7
MASS_POSITION_TOL = 1e-5
LOGITS_TOL = 1e-3


def read_jsonl(path: Path) -> Iterable[dict[str, Any]]:
    with open(path, "r", encoding="utf-8") as handle:
        for line in handle:
            line = line.strip()
            if line:
                yield json.loads(line)


def valid_obs(row: dict[str, Any], mode: str, problems: list[str], where: str) -> np.ndarray | None:
    obs = row.get("obs")
    if obs is None:
        problems.append(f"{where}: no obs field")
        return None
    if row.get("obs_mode") != mode:
        problems.append(f"{where}: obs_mode {row.get('obs_mode')!r}, expected {mode!r}")
        return None
    if len(obs) != OBS_DIM or any(v is None or not math.isfinite(v) for v in obs):
        problems.append(f"{where}: obs is not {OBS_DIM} finite floats")
        return None
    return np.asarray(obs, dtype=np.float32)


def check_mass(path: Path) -> dict[str, Any]:
    problems: list[str] = []
    frames = []
    stats_path = path.with_name("mass_stats.jsonl")
    if stats_path.exists():
        frames = [(r["t"], r["district_frame"]) for r in read_jsonl(stats_path) if "district_frame" in r]
    rows = list(read_jsonl(path))
    worst = {"needs": 0.0, "time": 0.0, "position": 0.0}
    with_obs = position_checked = fallback = 0
    ages = []
    for index, row in enumerate(rows):
        where = f"{path.name}:{index + 1}"
        obs = valid_obs(row, "legacy_mass", problems, where)
        if obs is None:
            continue
        with_obs += 1
        fallback += row.get("policy_action_index", -1) < 0
        age = row["t"] - row["obs_t"]
        ages.append(age)
        if age < -1e-6:
            problems.append(f"{where}: obs_t {row['obs_t']} is after t {row['t']}")
        worst["time"] = max(worst["time"], abs(float(obs[2]) - math.fmod(row["obs_t"], DAY_SECONDS) / DAY_SECONDS))
        # Needs and position are logged when the decision is applied. They are
        # only comparable with the vector when it was built on the same frame.
        if age <= 1e-6:
            worst["needs"] = max(worst["needs"], float(np.abs(obs[3:11] - np.asarray(row["needs"])).max()))
            if frames:
                _, (ox, oy, ex, ey) = min(frames, key=lambda f: abs(f[0] - row["t"]))
                unit = np.clip([(row["pos"][0] - ox) / ex, (row["pos"][1] - oy) / ey], 0.0, 1.0)
                worst["position"] = max(worst["position"], float(np.abs(obs[0:2] - unit).max()))
                position_checked += 1
    if worst["needs"] > MASS_NEEDS_TOL:
        problems.append(f"{path.name}: needs slots differ from the row by {worst['needs']:.3g}")
    if worst["time"] > TIME_SLOT_TOL:
        problems.append(f"{path.name}: time slot differs from obs_t by {worst['time']:.3g}")
    if worst["position"] > MASS_POSITION_TOL:
        problems.append(f"{path.name}: position slots differ from the row by {worst['position']:.3g}")
    return {
        "file": str(path), "rows": len(rows), "rows_with_obs": with_obs,
        "fallback_rows": int(fallback), "position_rows_checked": position_checked,
        "max_abs_error": worst, "max_obs_age_s": max(ages, default=0.0),
        "slots_outside_0_1": _outside_unit(rows), "problems": problems,
    }


def _outside_unit(rows: list[dict[str, Any]]) -> dict[str, int]:
    """Per-slot count of logged values outside [0, 1], the v3 training range."""
    counts: dict[str, int] = {}
    for row in rows:
        obs = row.get("obs")
        if not obs or len(obs) != OBS_DIM:
            continue
        for slot, value in enumerate(obs):
            if value is not None and not 0.0 <= value <= 1.0:
                counts[str(slot)] = counts.get(str(slot), 0) + 1
    return counts


def check_actor(paths: list[Path], session, table: PersonaTable) -> dict[str, Any]:
    problems: list[str] = []
    decisions = with_obs = replayed = 0
    worst = {"needs": 0.0, "time": 0.0, "logits": 0.0}
    top1_changed = 0
    all_rows: list[dict[str, Any]] = []
    batch_obs, batch_persona, batch_logits = [], [], []
    for path in paths:
        mode = None
        for index, row in enumerate(read_jsonl(path)):
            if row.get("event") == "session_start":
                mode = row.get("policy_mode")
            if row.get("event") != "decision":
                continue
            decisions += 1
            all_rows.append(row)
            where = f"{path.name}:{index + 1}"
            obs = valid_obs(row, "legacy_actor", problems, where)
            if obs is None:
                continue
            with_obs += 1
            worst["needs"] = max(worst["needs"], float(np.abs(obs[3:11] - np.asarray(row["needs"])).max()))
            worst["time"] = max(worst["time"], abs(float(obs[2]) - math.fmod(row["t"], DAY_SECONDS) / DAY_SECONDS))
            if "logits" in row and mode in ("HybridPCSP", "HybridNoPersona"):
                persona = table.vector(row["persona_id"]) if mode == "HybridPCSP" else np.zeros(
                    table.embeddings.shape[1], dtype=np.float32)
                batch_obs.append(obs)
                batch_persona.append(persona)
                batch_logits.append(row["logits"])
    if batch_obs:
        replay = onnx_logits(session, np.stack(batch_obs), np.stack(batch_persona))
        logged = np.asarray(batch_logits, dtype=np.float64)
        worst["logits"] = float(np.abs(replay - logged).max())
        top1_changed = int((replay.argmax(axis=1) != logged.argmax(axis=1)).sum())
        replayed = len(batch_obs)
    if worst["needs"] > ACTOR_NEEDS_TOL:
        problems.append(f"actor: needs slots differ from the row by {worst['needs']:.3g}")
    if worst["time"] > TIME_SLOT_TOL:
        problems.append(f"actor: time slot differs from t by {worst['time']:.3g}")
    if worst["logits"] > LOGITS_TOL:
        problems.append(f"actor: replayed logits differ from the logged ones by {worst['logits']:.3g}")
    return {
        "files": len(paths), "decisions": decisions, "decisions_with_obs": with_obs,
        "decisions_replayed": replayed, "replay_top1_changed": top1_changed,
        "max_abs_error": worst, "slots_outside_0_1": _outside_unit(all_rows), "problems": problems,
    }


def main() -> int:
    parser = argparse.ArgumentParser(description=__doc__, formatter_class=argparse.RawDescriptionHelpFormatter)
    parser.add_argument("sessions", nargs="+", type=Path)
    parser.add_argument("--out", type=Path, help="write the summary JSON here")
    args = parser.parse_args()

    mass_files = sorted(p for s in args.sessions for p in s.rglob("mass_trajectories.jsonl"))
    actor_files = sorted(p for s in args.sessions for p in s.rglob("agent_*.jsonl"))
    if not mass_files and not actor_files:
        print("no mass_trajectories.jsonl or agent_*.jsonl found", file=sys.stderr)
        return 2

    summary: dict[str, Any] = {"mass": [check_mass(p) for p in mass_files]}
    if actor_files:
        summary["actor"] = check_actor(actor_files, onnx_session(UE_ONNX), PersonaTable.from_json(UE_TABLE))
    problems = [p for m in summary["mass"] for p in m["problems"]]
    problems += summary.get("actor", {}).get("problems", [])
    summary["ok"] = not problems

    text = json.dumps(summary, indent=2)
    if args.out:
        args.out.parent.mkdir(parents=True, exist_ok=True)
        args.out.write_text(text + "\n", encoding="utf-8")
    print(text)
    return 0 if summary["ok"] else 1


if __name__ == "__main__":
    raise SystemExit(main())
