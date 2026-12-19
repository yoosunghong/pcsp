"""Tests for the v3-base observation/model contract (docs/improvement §2).

Run from research/:

    conda run -n pcsp python scripts/test_obs_contract.py
"""
from __future__ import annotations

import copy
import json
import sys
import tempfile
from pathlib import Path

import numpy as np

ROOT = Path(__file__).resolve().parents[1]
sys.path.insert(0, str(ROOT))

from scripts.build_obs_contract_fixture import (  # noqa: E402
    EXPECTED_PATH,
    INPUTS_PATH,
    RESEARCH_ONNX,
    RESEARCH_TABLE,
    onnx_logits,
    onnx_session,
)
from src.env.mini_inzoi import WORLD_OBJECTS  # noqa: E402
from src.env.mini_inzoi_v3 import MiniInzoiV3Env  # noqa: E402
from src.eval.obs_contract import (  # noqa: E402
    ContractError,
    DISCRETE_FIELDS,
    LOGITS_MAX_ABS_ERROR,
    OBS_FIELD_NAMES,
    PERSONA_COUNT,
    PERSONA_DIM,
    PersonaTable,
    expected_observations,
    reference_scenes,
    validate_observation,
    validate_scene,
)


def expect_error(label: str, fn) -> None:
    try:
        fn()
    except ContractError:
        return
    raise AssertionError(f"{label}: expected ContractError")


def scene_by_name(scenes, prefix: str):
    matches = [s for s in scenes if s["name"].startswith(prefix)]
    assert matches, prefix
    return matches[0]


def test_slot_layout() -> None:
    assert len(OBS_FIELD_NAMES) == 33
    assert OBS_FIELD_NAMES[11] == "nearest_bed", "slot 11 is bed, not Eat"
    assert list(WORLD_OBJECTS) == ["bed", "kitchen", "gym", "library", "desk", "sofa", "bathroom", "park"]
    assert OBS_FIELD_NAMES[19] == "nearby_share" and OBS_FIELD_NAMES[24] == "other0_x"
    assert DISCRETE_FIELDS == frozenset(range(11, 22))


def test_reference_scenes_cover_required_cases() -> None:
    scenes = reference_scenes()
    names = [s["name"] for s in scenes]
    assert len(names) == len(set(names))
    for scene in scenes:
        validate_scene(scene)

    # Initial reset really is the environment's reset state.
    env = MiniInzoiV3Env()
    env.reset(seed=0)
    reset = expected_observations(scene_by_name(scenes, "initial_reset"))
    for idx in range(4):
        assert np.array_equal(np.asarray(reset[idx]["obs"], dtype=np.float32), env._make_obs(idx))

    corners = expected_observations(scene_by_name(scenes, "map_corners"))
    assert [corners[i]["obs"][:2] for i in range(4)] == [[0.0, 0.0], [1.0, 1.0], [0.0, 1.0], [1.0, 0.0]]

    ties = expected_observations(scene_by_name(scenes, "nearest_object_ties"))
    assert [a["nearest_object_index"] for a in ties] == [0, 4, 1, 2], "earlier object wins a tie"

    order_scene = scene_by_name(scenes, "neighbour_order")
    order = expected_observations(order_scene)[0]["obs"]
    # Fixed index order 1,2,3 with ABSOLUTE coordinates, even though agent 3 is nearest.
    assert order[24:27] == [1.0, 1.0, 1.0]
    assert np.allclose(order[27:30], [0.8, 0.4, 10 / 19])
    assert np.allclose(order[30:33], [0.4, 0.6, 7 / 19])

    crowd = expected_observations(scene_by_name(scenes, "all_in_one_cell"))
    assert all(a["obs"][19] == 0.75 and a["nearby_count"] == 3 for a in crowd)

    caps = expected_observations(scene_by_name(scenes, "repeat_and_novelty_caps"))
    assert caps[0]["obs"][22:24] == [1.0, 1.0]
    assert caps[1]["obs"][22] == 1.0 and abs(caps[1]["obs"][23] - 0.65) < 1e-6

    assert expected_observations(scene_by_name(scenes, "midnight_hour_23"))[0]["obs"][2] == 1.0
    assert expected_observations(scene_by_name(scenes, "midnight_hour_0"))[0]["obs"][2] == 0.0


def test_raw_action_pairs_stay_distinguishable() -> None:
    """Raw IDs that UE merges must still produce different Python observations."""
    scenes = {s["name"]: s for s in reference_scenes()}

    def obs(prefix: str, agent: int):
        return expected_observations(scene_by_name(list(scenes.values()), prefix))[agent]["obs"]

    # nap(5) is not a social action; rest_with_others(14) is.
    assert obs("last_action_pair_5_14__5_", 0)[20:22] == [0.0, 0.0]
    assert obs("last_action_pair_5_14__14_", 0)[20:22] == [1.0, 0.0]
    # initiate(6) vs respond(7) differ only in the respond flag.
    assert obs("last_action_pair_6_7__6_", 0)[20:22] == [1.0, 0.0]
    assert obs("last_action_pair_6_7__7_", 0)[20:22] == [1.0, 1.0]
    # Every pair is visible to the *other* agents through last_action / 19.
    for first, second in ((5, 14), (6, 7), (16, 18), (4, 13), (17, 19)):
        a = obs(f"last_action_pair_{first}_{second}__{first}_", 2)
        b = obs(f"last_action_pair_{first}_{second}__{second}_", 2)
        assert abs(a[26] - first / 19) < 1e-6 and abs(b[26] - second / 19) < 1e-6
        assert a != b


def test_committed_fixture_matches_environment() -> None:
    inputs = json.loads(INPUTS_PATH.read_text(encoding="utf-8"))
    expected = json.loads(EXPECTED_PATH.read_text(encoding="utf-8"))
    assert [s["name"] for s in inputs["scenes"]] == [s["name"] for s in expected["scenes"]]
    assert "obs" not in json.dumps(inputs["scenes"]), "inputs must not carry expected vectors"
    for scene, want in zip(inputs["scenes"], expected["scenes"]):
        for got, stored in zip(expected_observations(scene), want["agents"]):
            assert got["obs"] == stored["obs"], scene["name"]
            assert all(0.0 <= v <= 1.0 for v in stored["obs"])


def test_persona_table_and_failure_inputs() -> None:
    table = PersonaTable.from_json(RESEARCH_TABLE)
    assert table.embeddings.shape == (PERSONA_COUNT, PERSONA_DIM)
    assert PersonaTable.row_index(1) == 0 and PersonaTable.row_index(300) == 299
    assert np.array_equal(table.vector(1), table.embeddings[0])
    assert np.array_equal(table.vector(300), table.embeddings[299])

    for bad_id in (0, -1, 301, 1.0, "1", True, None):
        expect_error(f"persona_id {bad_id!r}", lambda value=bad_id: PersonaTable.row_index(value))

    expect_error("wrong row count", lambda: PersonaTable(np.zeros((299, 64), dtype=np.float32)))
    expect_error("wrong dim", lambda: PersonaTable(np.zeros((300, 63), dtype=np.float32)))
    expect_error("integer dtype", lambda: PersonaTable(np.zeros((300, 64), dtype=np.int64)))
    poisoned = table.embeddings.copy()
    poisoned[5, 5] = np.nan
    expect_error("NaN", lambda: PersonaTable(poisoned))
    poisoned[5, 5] = np.inf
    expect_error("Inf", lambda: PersonaTable(poisoned))

    data = json.loads(RESEARCH_TABLE.read_text(encoding="utf-8"))
    with tempfile.TemporaryDirectory() as tmp:
        def write(mutate) -> Path:
            doc = copy.deepcopy(data)
            mutate(doc)
            path = Path(tmp) / "table.json"
            path.write_text(json.dumps(doc), encoding="utf-8")
            return path

        expect_error("header n_personas", lambda: PersonaTable.from_json(
            write(lambda d: d.__setitem__("n_personas", 299))))
        expect_error("header obs_dim", lambda: PersonaTable.from_json(
            write(lambda d: d.__setitem__("obs_dim", 78))))
        expect_error("truncated rows", lambda: PersonaTable.from_json(
            write(lambda d: d.__setitem__("embeddings", d["embeddings"][:-1]))))
        expect_error("short row", lambda: PersonaTable.from_json(
            write(lambda d: d["embeddings"].__setitem__(0, d["embeddings"][0][:-1]))))

    expect_error("obs length", lambda: validate_observation(np.zeros(32, dtype=np.float32)))
    bad_obs = np.zeros(33, dtype=np.float32)
    bad_obs[3] = np.nan
    expect_error("obs NaN", lambda: validate_observation(bad_obs))

    scene = copy.deepcopy(reference_scenes()[0])
    scene["agents"][0]["last_action"] = 20
    expect_error("raw action 20", lambda: validate_scene(scene))
    scene = copy.deepcopy(reference_scenes()[0])
    scene["agents"].pop()
    expect_error("three agents", lambda: validate_scene(scene))
    scene = copy.deepcopy(reference_scenes()[0])
    scene["agents"][1]["persona_id"] = 301
    expect_error("persona 301 in scene", lambda: validate_scene(scene))


def test_onnx_single_matches_batch_and_stored_logits() -> None:
    expected = json.loads(EXPECTED_PATH.read_text(encoding="utf-8"))
    table = PersonaTable.from_json(RESEARCH_TABLE)
    session = onnx_session(RESEARCH_ONNX)
    agents = [a for s in expected["scenes"] for a in s["agents"]]
    obs = np.asarray([a["obs"] for a in agents], dtype=np.float32)
    personas = np.stack([table.vector(a["persona_id"]) for a in agents])
    batch = onnx_logits(session, obs, personas)
    assert batch.shape == (len(agents), 20) and np.all(np.isfinite(batch))
    for idx, agent in enumerate(agents):
        single = onnx_logits(session, obs[idx], personas[idx])[0]
        assert np.abs(single - batch[idx]).max() <= LOGITS_MAX_ABS_ERROR
        assert np.abs(single - np.asarray(agent["logits_onnx"])).max() <= LOGITS_MAX_ABS_ERROR
        assert np.abs(single - np.asarray(agent["logits_torch"])).max() <= LOGITS_MAX_ABS_ERROR
    # Shuffled batch order must not change any row.
    order = np.random.RandomState(0).permutation(len(agents))
    shuffled = onnx_logits(session, obs[order], personas[order])
    assert np.abs(shuffled - batch[order]).max() <= LOGITS_MAX_ABS_ERROR


def main() -> int:
    tests = [
        test_slot_layout,
        test_reference_scenes_cover_required_cases,
        test_raw_action_pairs_stay_distinguishable,
        test_committed_fixture_matches_environment,
        test_persona_table_and_failure_inputs,
        test_onnx_single_matches_batch_and_stored_logits,
    ]
    for test in tests:
        test()
        print(f"[ok] {test.__name__}")
    print(f"{len(tests)} tests passed")
    return 0


if __name__ == "__main__":
    sys.exit(main())
