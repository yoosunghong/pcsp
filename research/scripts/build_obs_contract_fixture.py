"""Build the v3-base observation/model contract fixture shared with Unreal.

Outputs (paths relative to research/):

  data/obs_contract/v3_base_scenes.inputs.json
      4-agent reference scenes: positions, hour, needs, raw previous actions,
      repeat counters and persona IDs.  This is the ONLY file Unreal may read
      as input.
  data/obs_contract/v3_base_scenes.expected.json
      Expected 33-float vector per agent from the real
      ``MiniInzoiV3Env._make_obs`` plus 20 logits from the PyTorch checkpoint
      and from the exported ONNX file.  Unreal reads this only to compare.
  results/obs_contract/export_manifest.json
      Hashes and lineage of checkpoint -> ONNX / persona table -> UE copies.
  results/obs_contract/logits_python_vs_onnx.csv
      Per scene/agent PyTorch-vs-ONNX logit error, top-1 and top-2 margin.

Usage (from research/):

    conda run -n pcsp python scripts/build_obs_contract_fixture.py
    conda run -n pcsp python scripts/build_obs_contract_fixture.py --check

``--check`` rebuilds everything in memory and fails if the committed fixture
or the UE copies of the model files differ.
"""
from __future__ import annotations

import argparse
import csv
import json
import sys
from pathlib import Path
from typing import Any

import numpy as np

ROOT = Path(__file__).resolve().parents[1]
REPO = ROOT.parent
sys.path.insert(0, str(ROOT))

from src.eval.obs_contract import (  # noqa: E402
    CONTINUOUS_INPUT_MAX_ABS_ERROR,
    ContractError,
    EXPECTED_SCHEMA,
    LOGITS_MAX_ABS_ERROR,
    OBSERVATION_VERSION,
    OBS_FIELD_NAMES,
    PERSONA_COUNT,
    PERSONA_DIM,
    PersonaTable,
    build_inputs_document,
    expected_observations,
    sha256_file,
)
from src.env.v3_constants import ACTION_NAMES_V3, N_ACTIONS_V3, OBS_DIM_V3_BASE  # noqa: E402

FIXTURE_DIR = ROOT / "data" / "obs_contract"
INPUTS_PATH = FIXTURE_DIR / "v3_base_scenes.inputs.json"
EXPECTED_PATH = FIXTURE_DIR / "v3_base_scenes.expected.json"
RESULT_DIR = ROOT / "results" / "obs_contract"

CHECKPOINT = ROOT / "results" / "pcsp_v3" / "full" / "policy.pt"
RAW_EMBEDDINGS = ROOT / "results" / "embeddings" / "persona_embeddings_300.npy"
RESEARCH_ONNX = ROOT / "results" / "export_ue5" / "pcsp_actor_full.onnx"
RESEARCH_TABLE = ROOT / "results" / "export_ue5" / "persona_embeddings_full.json"
UE_ONNX = REPO / "ue" / "cnzoi" / "Content" / "PCSP" / "Models" / "pcsp_actor.onnx"
UE_TABLE = REPO / "ue" / "cnzoi" / "Content" / "PCSP" / "Data" / "persona_embeddings.json"
UE_ACTIVE_ABLATION = REPO / "ue" / "cnzoi" / "Content" / "PCSP" / "Models" / "active_ablation.txt"


def _rel(path: Path) -> str:
    return path.relative_to(REPO).as_posix()


def _dump(document: dict[str, Any]) -> str:
    return json.dumps(document, ensure_ascii=False, indent=1) + "\n"


def load_policy():
    import torch
    from src.training.pcsp_trainer import PCSPActorCritic

    policy = PCSPActorCritic(obs_dim=OBS_DIM_V3_BASE, n_actions=N_ACTIONS_V3, persona_dim=PERSONA_DIM)
    policy.load_state_dict(torch.load(CHECKPOINT, map_location="cpu", weights_only=True))
    return policy.eval()


def torch_logits(policy, obs: np.ndarray, raw_embedding: np.ndarray) -> np.ndarray:
    import torch

    with torch.no_grad():
        return policy.action_logits(
            torch.from_numpy(obs[None, :]), torch.from_numpy(raw_embedding[None, :])
        )[0].numpy().astype(np.float32)


def onnx_session(path: Path):
    import onnxruntime as ort

    session = ort.InferenceSession(str(path), providers=["CPUExecutionProvider"])
    shapes = {i.name: list(i.shape) for i in session.get_inputs()}
    outputs = {o.name: list(o.shape) for o in session.get_outputs()}
    if shapes.get("obs", [None, None])[1] != OBS_DIM_V3_BASE:
        raise ContractError(f"{path.name}: obs input is {shapes.get('obs')}, expected [batch,{OBS_DIM_V3_BASE}]")
    if shapes.get("persona_proj", [None, None])[1] != PERSONA_DIM:
        raise ContractError(f"{path.name}: persona_proj input is {shapes.get('persona_proj')}")
    if outputs.get("logits", [None, None])[1] != N_ACTIONS_V3:
        raise ContractError(f"{path.name}: logits output is {outputs.get('logits')}")
    return session


def onnx_logits(session, obs: np.ndarray, persona: np.ndarray) -> np.ndarray:
    return session.run(["logits"], {
        "obs": obs.astype(np.float32).reshape(-1, OBS_DIM_V3_BASE),
        "persona_proj": persona.astype(np.float32).reshape(-1, PERSONA_DIM),
    })[0]


def top2(logits: np.ndarray) -> tuple[int, int, float]:
    order = np.argsort(-logits, kind="stable")
    return int(order[0]), int(order[1]), float(logits[order[0]] - logits[order[1]])


def build_manifest(policy, table: PersonaTable) -> dict[str, Any]:
    """Hashes plus the checkpoint -> persona-table lineage check."""
    import torch

    raw = np.load(RAW_EMBEDDINGS).astype(np.float32)
    if raw.shape[0] != PERSONA_COUNT:
        raise ContractError(f"raw embeddings have {raw.shape[0]} rows, expected {PERSONA_COUNT}")
    with torch.no_grad():
        projected = policy.persona_proj(torch.from_numpy(raw)).numpy()
    lineage_error = np.abs(projected - table.embeddings).max(axis=1)
    hashes = {
        "checkpoint": sha256_file(CHECKPOINT),
        "raw_embeddings": sha256_file(RAW_EMBEDDINGS),
        "research_onnx": sha256_file(RESEARCH_ONNX),
        "research_persona_table": sha256_file(RESEARCH_TABLE),
        "ue_onnx": sha256_file(UE_ONNX),
        "ue_persona_table": sha256_file(UE_TABLE),
    }
    active = UE_ACTIVE_ABLATION.read_text(encoding="utf-8").strip() if UE_ACTIVE_ABLATION.exists() else ""
    return {
        "observation_version": OBSERVATION_VERSION,
        "model": "full",
        "ue_active_ablation": active,
        "paths": {
            "checkpoint": _rel(CHECKPOINT), "raw_embeddings": _rel(RAW_EMBEDDINGS),
            "research_onnx": _rel(RESEARCH_ONNX), "research_persona_table": _rel(RESEARCH_TABLE),
            "ue_onnx": _rel(UE_ONNX), "ue_persona_table": _rel(UE_TABLE),
        },
        "sha256": hashes,
        "ue_matches_research": {
            "onnx": hashes["ue_onnx"] == hashes["research_onnx"],
            "persona_table": hashes["ue_persona_table"] == hashes["research_persona_table"],
        },
        "persona_table": {
            "rows": int(table.embeddings.shape[0]), "dim": int(table.embeddings.shape[1]),
            "id_to_row": "row = persona_id - 1 (ID 1 -> row 0, ID 300 -> row 299)",
            "row_norm_min": float(np.linalg.norm(table.embeddings, axis=1).min()),
            "row_norm_max": float(np.linalg.norm(table.embeddings, axis=1).max()),
            "lineage_max_abs_error": float(lineage_error.max()),
            "lineage_error_id_1": float(lineage_error[0]),
            "lineage_error_id_300": float(lineage_error[PERSONA_COUNT - 1]),
            "distinct_rows": int(np.unique(table.embeddings, axis=0).shape[0]),
        },
        "tolerances": {
            "continuous_input_max_abs_error": CONTINUOUS_INPUT_MAX_ABS_ERROR,
            "logits_max_abs_error": LOGITS_MAX_ABS_ERROR,
        },
    }


def build_all() -> tuple[str, str, dict[str, Any], list[dict[str, Any]]]:
    inputs = build_inputs_document()
    inputs_text = _dump(inputs)

    policy = load_policy()
    table = PersonaTable.from_json(RESEARCH_TABLE)
    raw = np.load(RAW_EMBEDDINGS).astype(np.float32)
    session = onnx_session(RESEARCH_ONNX)
    manifest = build_manifest(policy, table)

    import hashlib
    expected_scenes = []
    rows: list[dict[str, Any]] = []
    for scene in inputs["scenes"]:
        agents_out = []
        for idx, expected in enumerate(expected_observations(scene)):
            persona_id = scene["agents"][idx]["persona_id"]
            obs = np.asarray(expected["obs"], dtype=np.float32)
            row = PersonaTable.row_index(persona_id)
            reference = torch_logits(policy, obs, raw[row])
            exported = onnx_logits(session, obs, table.vector(persona_id))[0]
            zero = onnx_logits(session, obs, np.zeros(PERSONA_DIM, dtype=np.float32))[0]
            best, second, margin = top2(exported)
            ref_best, _, ref_margin = top2(reference)
            error = float(np.abs(reference - exported).max())
            agents_out.append({
                **expected,
                "persona_id": persona_id,
                "logits_torch": [float(v) for v in reference],
                "logits_onnx": [float(v) for v in exported],
                "logits_onnx_zero_persona": [float(v) for v in zero],
                "top1": best,
            })
            rows.append({
                "scene": scene["name"], "agent": idx, "persona_id": persona_id,
                "max_abs_error": f"{error:.3e}",
                "top1_torch": ref_best, "top1_onnx": best,
                "top1_name": ACTION_NAMES_V3[best], "top2_onnx": second,
                "top1_margin_torch": f"{ref_margin:.6f}", "top1_margin_onnx": f"{margin:.6f}",
                "top1_flip": int(ref_best != best),
                "top1_zero_persona": int(np.argmax(zero)),
                "within_tolerance": int(error <= LOGITS_MAX_ABS_ERROR),
            })
        expected_scenes.append({"name": scene["name"], "agents": agents_out})

    expected_doc = {
        "schema": EXPECTED_SCHEMA,
        "observation_version": OBSERVATION_VERSION,
        "inputs_sha256": hashlib.sha256(inputs_text.encode("utf-8")).hexdigest(),
        "onnx_sha256": manifest["sha256"]["research_onnx"],
        "persona_table_sha256": manifest["sha256"]["research_persona_table"],
        "checkpoint_sha256": manifest["sha256"]["checkpoint"],
        "field_names": OBS_FIELD_NAMES,
        "scenes": expected_scenes,
    }
    return inputs_text, _dump(expected_doc), manifest, rows


def failures(manifest: dict[str, Any], rows: list[dict[str, Any]]) -> list[str]:
    problems = []
    if manifest["ue_active_ablation"] != "full":
        problems.append(f"UE active_ablation.txt is {manifest['ue_active_ablation']!r}, expected 'full'")
    for name, ok in manifest["ue_matches_research"].items():
        if not ok:
            problems.append(f"UE {name} hash differs from research export")
    table = manifest["persona_table"]
    if table["lineage_max_abs_error"] > 1e-5:
        problems.append(f"persona table does not reproduce from checkpoint (max err {table['lineage_max_abs_error']:.3e})")
    if table["distinct_rows"] != PERSONA_COUNT:
        problems.append(f"persona table has only {table['distinct_rows']} distinct rows")
    bad = [r for r in rows if not r["within_tolerance"]]
    if bad:
        problems.append(f"{len(bad)} scene/agent rows exceed logits tolerance {LOGITS_MAX_ABS_ERROR}")
    return problems


def main() -> int:
    parser = argparse.ArgumentParser(description=__doc__.split("\n\n")[0])
    parser.add_argument("--check", action="store_true",
                        help="verify committed fixture files instead of writing them")
    args = parser.parse_args()

    inputs_text, expected_text, manifest, rows = build_all()
    problems = failures(manifest, rows)

    if args.check:
        for path, text in ((INPUTS_PATH, inputs_text), (EXPECTED_PATH, expected_text)):
            if not path.exists():
                problems.append(f"missing {_rel(path)}")
            elif path.read_text(encoding="utf-8") != text:
                problems.append(f"{_rel(path)} is stale; rerun without --check")
    else:
        FIXTURE_DIR.mkdir(parents=True, exist_ok=True)
        RESULT_DIR.mkdir(parents=True, exist_ok=True)
        INPUTS_PATH.write_text(inputs_text, encoding="utf-8", newline="\n")
        EXPECTED_PATH.write_text(expected_text, encoding="utf-8", newline="\n")
        (RESULT_DIR / "export_manifest.json").write_text(_dump(manifest), encoding="utf-8", newline="\n")
        with open(RESULT_DIR / "logits_python_vs_onnx.csv", "w", encoding="utf-8", newline="") as handle:
            writer = csv.DictWriter(handle, fieldnames=list(rows[0].keys()), lineterminator="\n")
            writer.writeheader()
            writer.writerows(rows)
        print(f"[write] {_rel(INPUTS_PATH)}")
        print(f"[write] {_rel(EXPECTED_PATH)}")
        print(f"[write] {_rel(RESULT_DIR / 'export_manifest.json')}")
        print(f"[write] {_rel(RESULT_DIR / 'logits_python_vs_onnx.csv')}")

    worst = max(float(r["max_abs_error"]) for r in rows)
    flips = sum(r["top1_flip"] for r in rows)
    print(f"scenes={len(rows) // 4} agent_rows={len(rows)} "
          f"torch_vs_onnx_max_abs_error={worst:.3e} top1_flips={flips}")
    print(f"persona lineage max_abs_error={manifest['persona_table']['lineage_max_abs_error']:.3e} "
          f"ue_matches_research={manifest['ue_matches_research']}")
    for problem in problems:
        print(f"[FAIL] {problem}")
    return 1 if problems else 0


if __name__ == "__main__":
    sys.exit(main())
