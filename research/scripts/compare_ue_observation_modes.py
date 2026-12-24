"""Compare the legacy and the candidate city observation on the same UE states.

The city encoding is `v3_city_2` since 2026-12-21 (`v3_city_1` before; see
`check_ue_logged_observations.CITY_MODES`). Rows of both versions are read; the
summary names the versions it saw under "city_modes".

With `pcsp.TrajectoryLogObservations 2` a decision row carries two encodings of
one world state: `"obs"` (the vector the policy was given) and `"obs_alt"` (the
same state through the encoder that was not selected). This script reads such
rows and reports, per encoder and per slot,

  * values outside [0, 1];
  * values v3 training cannot produce for that slot (slots 3-10, the needs,
    only have to lie in [0, 1]);
  * the share of zeros and the number of distinct values;

and, by pushing both vectors and the row's persona through the exported ONNX
model, how far the logits move and how often the top-1 action changes.

It compares inputs and logits only. It says nothing about which encoder gives
better behaviour in the city: no behaviour run is evaluated here.

Usage (from `research/`):
    python scripts/compare_ue_observation_modes.py <session dir> [...] [--out summary.json]
"""
from __future__ import annotations

import argparse
import json
import sys
from collections import Counter
from pathlib import Path
from typing import Any

import numpy as np

ROOT = Path(__file__).resolve().parents[1]
sys.path.insert(0, str(ROOT))

from scripts.build_obs_contract_fixture import UE_ONNX, UE_TABLE, onnx_logits, onnx_session  # noqa: E402
from scripts.check_ue_logged_observations import (  # noqa: E402
    CITY_MODES,
    OBS_DIM,
    read_jsonl,
    v3_support_violations,
)
from src.env.v3_constants import ACTION_NAMES_V3  # noqa: E402
from src.eval.obs_contract import PersonaTable  # noqa: E402


def _vector(values: Any) -> np.ndarray | None:
    if not isinstance(values, list) or len(values) != OBS_DIM or any(v is None for v in values):
        return None
    return np.asarray(values, dtype=np.float32)


def collect(sessions: list[Path]) -> dict[str, list[dict[str, Any]]]:
    """Rows that carry both encodings, grouped by tier ("mass" / "actor")."""
    out: dict[str, list[dict[str, Any]]] = {"mass": [], "actor": []}
    skipped = Counter()
    for session in sessions:
        for path in sorted(session.rglob("mass_trajectories.jsonl")):
            for row in read_jsonl(path):
                _add(out["mass"], row, "HybridPCSP", skipped)
        for path in sorted(session.rglob("agent_*.jsonl")):
            policy_mode = None
            for row in read_jsonl(path):
                if row.get("event") == "session_start":
                    policy_mode = row.get("policy_mode")
                elif row.get("event") == "decision":
                    _add(out["actor"], row, policy_mode, skipped)
    out["skipped"] = dict(skipped)  # type: ignore[assignment]
    return out


def _add(rows: list[dict[str, Any]], row: dict[str, Any], policy_mode: str | None, skipped: Counter) -> None:
    obs, alt = _vector(row.get("obs")), _vector(row.get("obs_alt"))
    if obs is None or alt is None:
        skipped["no_pair"] += 1
        return
    modes = {row.get("obs_mode"): obs, row.get("obs_alt_mode"): alt}
    legacy = [m for m in modes if m not in CITY_MODES]
    city = [m for m in modes if m in CITY_MODES]
    if len(city) != 1 or len(legacy) != 1:
        skipped["unexpected_modes"] += 1
        return
    rows.append({"legacy": modes[legacy[0]], "city": modes[city[0]], "legacy_mode": legacy[0],
                 "city_mode": city[0],
                 "sent": row["obs_mode"], "persona_id": row["persona_id"], "policy_mode": policy_mode})


def slot_stats(vectors: np.ndarray) -> dict[str, Any]:
    outside = ((vectors < 0.0) | (vectors > 1.0)).sum(axis=0)
    off_support = np.zeros(OBS_DIM, dtype=int)
    rows_off = 0
    for vector in vectors:
        bad = v3_support_violations(vector)
        rows_off += bool(bad)
        off_support[bad] += 1
    return {
        "rows": int(len(vectors)),
        "rows_with_any_slot_off_v3_support": int(rows_off),
        "slots_outside_0_1": {str(s): int(c) for s, c in enumerate(outside) if c},
        "slots_off_v3_support": {str(s): int(c) for s, c in enumerate(off_support) if c},
        "zero_share_by_slot": [round(float(x), 4) for x in (vectors == 0.0).mean(axis=0)],
        "distinct_values_by_slot": [int(len(np.unique(vectors[:, s]))) for s in range(OBS_DIM)],
    }


def compare_tier(rows: list[dict[str, Any]], session, table: PersonaTable) -> dict[str, Any]:
    legacy = np.stack([r["legacy"] for r in rows])
    city = np.stack([r["city"] for r in rows])
    summary: dict[str, Any] = {
        "rows": len(rows),
        "legacy_mode": sorted({r["legacy_mode"] for r in rows}),
        "city_modes": sorted({r["city_mode"] for r in rows}),
        "sent_to_policy": dict(Counter(r["sent"] for r in rows)),
        "legacy": slot_stats(legacy),
        "city": slot_stats(city),
        "slots_that_differ": {str(s): int(c) for s, c in enumerate((legacy != city).sum(axis=0)) if c},
    }
    replay = [i for i, r in enumerate(rows) if r["policy_mode"] in ("HybridPCSP", "HybridNoPersona")]
    if replay:
        persona = np.stack([
            table.vector(rows[i]["persona_id"]) if rows[i]["policy_mode"] == "HybridPCSP"
            else np.zeros(table.embeddings.shape[1], dtype=np.float32) for i in replay])
        logits_legacy = onnx_logits(session, legacy[replay], persona)
        logits_city = onnx_logits(session, city[replay], persona)
        delta = np.abs(logits_legacy - logits_city)
        top_legacy, top_city = logits_legacy.argmax(axis=1), logits_city.argmax(axis=1)

        def histogram(top: np.ndarray) -> dict[str, int]:
            return {ACTION_NAMES_V3[a]: int(c) for a, c in sorted(Counter(top.tolist()).items())}

        summary["logits"] = {
            "rows_replayed": len(replay),
            "max_abs_delta": float(delta.max()),
            "mean_abs_delta": float(delta.mean()),
            "top1_changed": int((top_legacy != top_city).sum()),
            "top1_changed_share": float((top_legacy != top_city).mean()),
            "top1_legacy": histogram(top_legacy),
            "top1_city": histogram(top_city),
            "distinct_top1_legacy": int(len(set(top_legacy.tolist()))),
            "distinct_top1_city": int(len(set(top_city.tolist()))),
        }
    return summary


def main() -> int:
    parser = argparse.ArgumentParser(description=__doc__, formatter_class=argparse.RawDescriptionHelpFormatter)
    parser.add_argument("sessions", nargs="+", type=Path)
    parser.add_argument("--out", type=Path, help="write the summary JSON here")
    args = parser.parse_args()

    rows = collect(args.sessions)
    summary: dict[str, Any] = {"sessions": [s.name for s in args.sessions], "skipped_rows": rows.pop("skipped")}
    if not rows["mass"] and not rows["actor"]:
        print("no row carries both obs and obs_alt (run with pcsp.TrajectoryLogObservations 2)", file=sys.stderr)
        return 2
    session, table = onnx_session(UE_ONNX), PersonaTable.from_json(UE_TABLE)
    for tier in ("mass", "actor"):
        if rows[tier]:
            summary[tier] = compare_tier(rows[tier], session, table)

    text = json.dumps(summary, indent=2)
    if args.out:
        args.out.parent.mkdir(parents=True, exist_ok=True)
        args.out.write_text(text + "\n", encoding="utf-8")
    print(text)
    return 0


if __name__ == "__main__":
    raise SystemExit(main())
