"""Per-slot observation error and logits change: UE legacy encoders vs the v3 contract.

Two sources for the UE-side vectors:

  --dump PATH   output of the UE automation test
                ``PCSP.ObservationContract.LegacyPathsDifferenceIsRecorded``
                (default location: ue/cnzoi/Saved/PCSP/ObsContract/ue_observations.json).
                This is the authoritative source.
  --transcription
                a line-by-line Python transcription of
                ``PCSPObservationContract::BuildLegacy{Actor,Mass}Observation`` and of the
                scene adapters in ``PCSPObservationContractTests.cpp``.  Use it only where
                the UE build cannot run; outputs are labelled ``python_transcription``.

With both flags the script additionally checks that the transcription reproduces the UE
dump, which is the evidence that a transcription-only table can be trusted.

Outputs under research/results/obs_contract/:

  obs_slot_error_<source>.csv        33 rows x (actor, mass): rows differing, max/mean abs
                                     error, values outside the training range [0,1]
  logits_change_<source>.csv         per scene/agent/path: max abs logit change, JS
                                     divergence (base 2), top-1 before/after
  ue_comparison_<source>.json        summary

Usage (from research/):

    conda run -n pcsp python scripts/compare_obs_contract_ue.py --transcription
    conda run -n pcsp python scripts/compare_obs_contract_ue.py --dump ../ue/cnzoi/Saved/PCSP/ObsContract/ue_observations.json
"""
from __future__ import annotations

import argparse
import csv
import json
import math
import sys
from pathlib import Path
from typing import Any

import numpy as np

ROOT = Path(__file__).resolve().parents[1]
REPO = ROOT.parent
sys.path.insert(0, str(ROOT))

from scripts.build_obs_contract_fixture import (  # noqa: E402
    EXPECTED_PATH,
    INPUTS_PATH,
    RESEARCH_ONNX,
    RESEARCH_TABLE,
    RESULT_DIR,
    onnx_logits,
    onnx_session,
)
from src.env.v3_constants import ACTION_NAMES_V3  # noqa: E402
from src.eval.obs_contract import (  # noqa: E402
    CONTINUOUS_INPUT_MAX_ABS_ERROR,
    DISCRETE_FIELDS,
    OBS_FIELD_NAMES,
    PersonaTable,
    sha256_file,
)

F = np.float32
PATHS = ("legacy_actor", "legacy_mass")

# PCSPPolicySubsystem.cpp V3ToUE followed by ActionToCategory, then
# PCSPObservationContract::LegacyCategorySlot.  raw v3 action -> slot 11..18.
RAW_ACTION_TO_MASS_SLOT = {
    0: 13, 1: 13,            # Work
    2: 11, 3: 11,            # Eat
    4: 12, 5: 12,            # sleep, nap -> RestAlone / RestWithOthers -> Rest
    6: 17, 7: 17,            # Social
    8: 15, 9: 15,            # Exercise
    10: 14, 11: 14,          # Study
    12: 16,                  # Hygiene
    13: 12, 14: 12,          # Rest
    15: 18,                  # BrowseArea -> Shop -> shared last slot
    16: 18, 17: 18, 18: 18, 19: 18,  # LeisureOutdoor / ObserveCrowd -> Observe
}
# Raw actions whose UE action is SocializeInitiate, SocializeRespond or RestWithOthers.
RAW_ACTIONS_MASS_SOCIAL = {5, 6, 7, 14}
# PCSPObservationContract::ObjectCategory -> LegacyCategorySlot, per object index.
OBJECT_TO_ACTOR_SLOT = [12, 11, 15, 14, 13, 18, 16, 18]

DAY_SECONDS = F(600.0)
HALF_SIZE = 3000.0


def nearby_count(scene: dict[str, Any], idx: int) -> int:
    x, y = scene["agents"][idx]["position"]
    return sum(
        1 for j, other in enumerate(scene["agents"])
        if j != idx and max(abs(other["position"][0] - x), abs(other["position"][1] - y)) <= 1)


def transcribe_mass(scene: dict[str, Any], idx: int) -> np.ndarray:
    agent = scene["agents"][idx]
    obs = np.zeros(33, dtype=F)
    obs[0] = F(agent["position"][0] / 5.0)
    obs[1] = F(agent["position"][1] / 5.0)
    now = F(scene["time_of_day"]) / F(24.0) * DAY_SECONDS
    obs[2] = np.fmod(now, DAY_SECONDS) / DAY_SECONDS
    obs[3:11] = np.asarray(agent["needs"], dtype=F)
    obs[RAW_ACTION_TO_MASS_SLOT[agent["last_action"]]] = 1.0
    obs[19] = min(max(F(nearby_count(scene, idx)) / F(4), F(0)), F(0.75))
    obs[20] = 1.0 if agent["last_action"] in RAW_ACTIONS_MASS_SOCIAL else 0.0
    obs[21] = 1.0 if agent["last_action"] == 7 else 0.0
    run = F(agent["novelty_steps"])
    obs[22] = min(run, F(6)) / F(6)
    obs[23] = min(run, F(20)) / F(20)
    return obs


def _actor_world(cell) -> np.ndarray:
    return np.asarray([(cell[0] / 5.0 * 2.0 - 1.0) * HALF_SIZE, (cell[1] / 5.0 * 2.0 - 1.0) * HALF_SIZE])


def transcribe_actor(scene: dict[str, Any], idx: int, objects: list[tuple[int, int]]) -> np.ndarray:
    agent = scene["agents"][idx]
    obs = np.zeros(33, dtype=F)
    location = _actor_world(agent["position"])
    obs[0] = F(min(max((location[0] / HALF_SIZE + 1.0) * 0.5, 0.0), 1.0))
    obs[1] = F(min(max((location[1] / HALF_SIZE + 1.0) * 0.5, 0.0), 1.0))
    time_seconds = F(scene["time_of_day"]) / F(24.0) * DAY_SECONDS
    obs[2] = np.fmod(time_seconds, DAY_SECONDS) / DAY_SECONDS
    obs[3:11] = np.asarray(agent["needs"], dtype=F)
    for object_index, cell in enumerate(objects):
        if tuple(agent["position"]) == cell:
            obs[OBJECT_TO_ACTOR_SLOT[object_index]] = 1.0
            break
    obs[19] = min(max(F(nearby_count(scene, idx)) / F(10), F(0)), F(1))
    # [20], [21]: mean affinity and recency; a 4-agent scene carries no history.
    cycle = DAY_SECONDS * F(3)
    phase = (np.fmod(time_seconds, cycle) / cycle) * F(2) * F(math.pi)
    obs[22] = F(math.sin(float(phase)))
    obs[23] = F(math.cos(float(phase)))
    others = [j for j in range(4) if j != idx]
    others.sort(key=lambda j: (scene["agents"][j]["position"][0] - agent["position"][0]) ** 2
                + (scene["agents"][j]["position"][1] - agent["position"][1]) ** 2)  # stable
    for n, other in enumerate(others):
        rel = _actor_world(scene["agents"][other]["position"]) - location
        obs[24 + 3 * n] = F(min(max(rel[0] / HALF_SIZE, -1.0), 1.0))
        obs[25 + 3 * n] = F(min(max(rel[1] / HALF_SIZE, -1.0), 1.0))
    return obs


def transcription_dump(inputs: dict[str, Any], expected: dict[str, Any]) -> dict[str, Any]:
    objects = [(o["x"], o["y"]) for o in inputs["world_objects"]]
    scenes = []
    for scene, want in zip(inputs["scenes"], expected["scenes"]):
        scenes.append({"name": scene["name"], "agents": [{
            "reference": want["agents"][idx]["obs"],
            "legacy_actor": [float(v) for v in transcribe_actor(scene, idx, objects)],
            "legacy_mass": [float(v) for v in transcribe_mass(scene, idx)],
        } for idx in range(4)]})
    return {"schema": "pcsp.obs_contract.ue_dump/1", "scenes": scenes}


def softmax(logits: np.ndarray) -> np.ndarray:
    z = logits.astype(np.float64) - logits.max()
    p = np.exp(z)
    return p / p.sum()


def js_divergence_bits(p: np.ndarray, q: np.ndarray) -> float:
    m = 0.5 * (p + q)

    def kl(a, b):
        mask = a > 0
        return float(np.sum(a[mask] * np.log2(a[mask] / b[mask])))

    return 0.5 * kl(p, m) + 0.5 * kl(q, m)


def analyse(dump: dict[str, Any], inputs: dict[str, Any], expected: dict[str, Any], source: str) -> dict[str, Any]:
    names = [s["name"] for s in dump["scenes"]]
    if names != [s["name"] for s in expected["scenes"]]:
        raise SystemExit("dump scene list does not match the committed fixture")

    reference = np.asarray([a["obs"] for s in expected["scenes"] for a in s["agents"]], dtype=F)
    ue_reference = np.asarray([a["reference"] for s in dump["scenes"] for a in s["agents"]], dtype=F)
    vectors = {path: np.asarray([a[path] for s in dump["scenes"] for a in s["agents"]], dtype=F) for path in PATHS}
    rows = reference.shape[0]
    tolerance = np.asarray([0.0 if i in DISCRETE_FIELDS else CONTINUOUS_INPUT_MAX_ABS_ERROR for i in range(33)])

    reference_error = np.abs(ue_reference - reference)
    reference_ok = bool(np.all(reference_error <= tolerance[None, :]) and np.all(np.isfinite(ue_reference)))

    slot_rows = []
    for slot in range(33):
        row: dict[str, Any] = {"slot": slot, "field": OBS_FIELD_NAMES[slot],
                               "kind": "discrete" if slot in DISCRETE_FIELDS else "continuous"}
        for path in PATHS:
            error = np.abs(vectors[path][:, slot] - reference[:, slot])
            short = path.replace("legacy_", "")
            row[f"{short}_rows_differing"] = int(np.count_nonzero(error > tolerance[slot]))
            row[f"{short}_max_abs_error"] = f"{float(error.max()):.6f}"
            row[f"{short}_mean_abs_error"] = f"{float(error.mean()):.6f}"
            row[f"{short}_outside_0_1"] = int(np.count_nonzero(
                (vectors[path][:, slot] < 0.0) | (vectors[path][:, slot] > 1.0)))
            row[f"{short}_always_zero"] = int(not np.any(vectors[path][:, slot]))
        slot_rows.append(row)

    table = PersonaTable.from_json(RESEARCH_TABLE)
    session = onnx_session(RESEARCH_ONNX)
    persona_ids = [a["persona_id"] for s in inputs["scenes"] for a in s["agents"]]
    personas = np.stack([table.vector(pid) for pid in persona_ids])
    base_logits = onnx_logits(session, reference, personas)
    logits_rows = []
    summary_paths: dict[str, Any] = {}
    for path in PATHS:
        path_logits = onnx_logits(session, vectors[path], personas)
        delta = np.abs(path_logits - base_logits).max(axis=1)
        js = np.asarray([js_divergence_bits(softmax(base_logits[i]), softmax(path_logits[i])) for i in range(rows)])
        top_before = base_logits.argmax(axis=1)
        top_after = path_logits.argmax(axis=1)
        for i in range(rows):
            ordered = np.sort(base_logits[i])[::-1]
            logits_rows.append({
                "scene": names[i // 4], "agent": i % 4, "persona_id": persona_ids[i], "path": path,
                "max_abs_logit_change": f"{float(delta[i]):.6f}",
                "js_divergence_bits": f"{float(js[i]):.6f}",
                "top1_reference": int(top_before[i]), "top1_reference_name": ACTION_NAMES_V3[top_before[i]],
                "top1_path": int(top_after[i]), "top1_path_name": ACTION_NAMES_V3[top_after[i]],
                "top1_changed": int(top_before[i] != top_after[i]),
                "reference_top1_margin": f"{float(ordered[0] - ordered[1]):.6f}",
            })
        differing = [r["slot"] for r in slot_rows if r[f"{path.replace('legacy_', '')}_rows_differing"]]
        summary_paths[path] = {
            "slots_differing": differing,
            "slots_matching": [s for s in range(33) if s not in differing],
            "values_outside_0_1": int(np.count_nonzero((vectors[path] < 0) | (vectors[path] > 1))),
            "max_abs_logit_change": float(delta.max()),
            "median_abs_logit_change": float(np.median(delta)),
            "mean_js_divergence_bits": float(js.mean()),
            "max_js_divergence_bits": float(js.max()),
            "top1_changed_rows": int(np.count_nonzero(top_before != top_after)),
            "top1_changed_rate": float(np.mean(top_before != top_after)),
        }

    RESULT_DIR.mkdir(parents=True, exist_ok=True)
    for name, data in ((f"obs_slot_error_{source}.csv", slot_rows), (f"logits_change_{source}.csv", logits_rows)):
        with open(RESULT_DIR / name, "w", encoding="utf-8", newline="") as handle:
            writer = csv.DictWriter(handle, fieldnames=list(data[0].keys()), lineterminator="\n")
            writer.writeheader()
            writer.writerows(data)

    summary = {
        "source": source,
        "scope": "4-agent v3-base reference scenes only; says nothing about the city map",
        "rows": rows, "scenes": len(names),
        "fixture_inputs_sha256": sha256_file(INPUTS_PATH),
        "fixture_expected_sha256": sha256_file(EXPECTED_PATH),
        "onnx_sha256": sha256_file(RESEARCH_ONNX),
        "reference_encoder": {
            "max_abs_error_vs_python": float(reference_error.max()),
            "within_contract": reference_ok,
        },
        "softmax_temperature": 1.0,
        "paths": summary_paths,
    }
    (RESULT_DIR / f"ue_comparison_{source}.json").write_text(
        json.dumps(summary, indent=1) + "\n", encoding="utf-8", newline="\n")
    return summary


def main() -> int:
    parser = argparse.ArgumentParser(description=__doc__.split("\n\n")[0])
    parser.add_argument("--dump", type=Path, help="ue_observations.json written by the UE automation test")
    parser.add_argument("--transcription", action="store_true", help="use the Python transcription")
    args = parser.parse_args()
    if not args.dump and not args.transcription:
        parser.error("give --dump PATH, --transcription, or both")

    inputs = json.loads(INPUTS_PATH.read_text(encoding="utf-8"))
    expected = json.loads(EXPECTED_PATH.read_text(encoding="utf-8"))
    status = 0

    transcribed = transcription_dump(inputs, expected) if args.transcription else None
    ue_dump = json.loads(args.dump.read_text(encoding="utf-8")) if args.dump else None

    if ue_dump is not None:
        summary = analyse(ue_dump, inputs, expected, "ue_dump")
        if not summary["reference_encoder"]["within_contract"]:
            print("[FAIL] UE reference encoder does not reproduce the Python vectors")
            status = 1
        _report(summary)
    if transcribed is not None:
        _report(analyse(transcribed, inputs, expected, "python_transcription"))
    if ue_dump is not None and transcribed is not None:
        worst = 0.0
        for a, b in zip(ue_dump["scenes"], transcribed["scenes"]):
            for agent_a, agent_b in zip(a["agents"], b["agents"]):
                for path in PATHS:
                    worst = max(worst, float(np.abs(
                        np.asarray(agent_a[path], dtype=F) - np.asarray(agent_b[path], dtype=F)).max()))
        print(f"transcription vs UE dump: max abs difference {worst:.3e}")
        if worst > CONTINUOUS_INPUT_MAX_ABS_ERROR:
            print("[FAIL] the Python transcription has drifted from the UE encoders")
            status = 1
    return status


def _report(summary: dict[str, Any]) -> None:
    print(f"== {summary['source']}: {summary['scenes']} scenes, {summary['rows']} rows ==")
    print(f"reference encoder max abs error vs Python: {summary['reference_encoder']['max_abs_error_vs_python']:.3e}")
    for path, data in summary["paths"].items():
        print(f"{path}: {len(data['slots_differing'])}/33 slots differ {data['slots_differing']}")
        print(f"  values outside [0,1]: {data['values_outside_0_1']}  "
              f"max |dlogit| {data['max_abs_logit_change']:.3f}  "
              f"mean JS {data['mean_js_divergence_bits']:.4f} bits  "
              f"top-1 changed {data['top1_changed_rows']}/{summary['rows']} ({data['top1_changed_rate']:.1%})")


if __name__ == "__main__":
    sys.exit(main())
