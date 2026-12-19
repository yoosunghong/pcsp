"""Observation / model contract between Mini-Inzoi v3 (base) and the UE runtime.

The trained ``full`` policy reads a 33-float observation produced by
``MiniInzoiV3Env._make_obs`` for a 4-agent scene.  Shipping the same ONNX file to
Unreal does not guarantee that Unreal describes a situation the same way, so this
module pins the contract down as data:

* a set of named 4-agent reference scenes (inputs only),
* the expected 33-float vector per agent, produced by the *real* ``_make_obs``,
* validated access to the 300 x 64 projected persona table.

Nothing here re-implements the observation; expected vectors always come from
the environment class itself.
"""
from __future__ import annotations

import hashlib
import json
import math
from pathlib import Path
from typing import Any

import numpy as np

from src.env.mini_inzoi import NEED_NAMES, WORLD_OBJECTS
from src.env.mini_inzoi_v3 import (
    GRID_SIZE,
    MAX_NOVEL_STEPS,
    MAX_REPEAT,
    MiniInzoiV3Env,
    N_AGENTS,
)
from src.env.v3_constants import ACTION_NAMES_V3, N_ACTIONS_V3, N_NEEDS_V3, OBS_DIM_V3_BASE

OBSERVATION_VERSION = "v3_base_33"
INPUTS_SCHEMA = "pcsp.obs_contract.inputs/1"
EXPECTED_SCHEMA = "pcsp.obs_contract.expected/1"

PERSONA_COUNT = 300
PERSONA_DIM = 64

# Tolerances proposed by docs/improvement (design.json -> contract).
CONTINUOUS_INPUT_MAX_ABS_ERROR = 1e-6
LOGITS_MAX_ABS_ERROR = 1e-3

# Human-readable name per observation slot; index == position in the vector.
OBS_FIELD_NAMES: list[str] = (
    ["pos_x", "pos_y", "time_of_day"]
    + [f"need_{name}" for name in NEED_NAMES]
    + [f"nearest_{name}" for name in WORLD_OBJECTS]
    + ["nearby_share", "last_was_social", "last_was_respond", "repeat_norm", "novelty_norm"]
    + [f"other{k}_{part}" for k in range(N_AGENTS - 1) for part in ("x", "y", "last_action")]
)
assert len(OBS_FIELD_NAMES) == OBS_DIM_V3_BASE

# Slots whose training support is a finite set; these must match exactly.
DISCRETE_FIELDS: frozenset[int] = frozenset(range(11, 22))


class ContractError(ValueError):
    """Raised when a file or request violates the observation/model contract."""


def sha256_file(path: Path) -> str:
    digest = hashlib.sha256()
    with open(path, "rb") as handle:
        for chunk in iter(lambda: handle.read(1 << 20), b""):
            digest.update(chunk)
    return digest.hexdigest()


# ---------------------------------------------------------------------------
# Persona table
# ---------------------------------------------------------------------------

class PersonaTable:
    """Validated 300 x 64 projected persona table, addressed by 1-based ID."""

    def __init__(self, embeddings: np.ndarray) -> None:
        array = np.asarray(embeddings)
        if array.ndim != 2 or array.shape != (PERSONA_COUNT, PERSONA_DIM):
            raise ContractError(
                f"persona table must be {PERSONA_COUNT}x{PERSONA_DIM}, got {array.shape}")
        if not np.issubdtype(array.dtype, np.floating):
            raise ContractError(f"persona table must be floating point, got {array.dtype}")
        if not np.all(np.isfinite(array)):
            raise ContractError("persona table contains non-finite values")
        self.embeddings = array.astype(np.float32)

    @classmethod
    def from_json(cls, path: Path) -> "PersonaTable":
        with open(path, "r", encoding="utf-8") as handle:
            data = json.load(handle)
        for key, want in (("n_personas", PERSONA_COUNT), ("persona_dim", PERSONA_DIM),
                          ("obs_dim", OBS_DIM_V3_BASE), ("n_actions", N_ACTIONS_V3)):
            if data.get(key) != want:
                raise ContractError(f"{path.name}: {key}={data.get(key)!r}, expected {want}")
        rows = data.get("embeddings")
        if not isinstance(rows, list) or any(
                not isinstance(row, list) or len(row) != PERSONA_DIM for row in rows):
            raise ContractError(f"{path.name}: embeddings is not a list of {PERSONA_DIM}-float rows")
        return cls(np.asarray(rows, dtype=np.float64))

    @staticmethod
    def row_index(persona_id: int) -> int:
        """1-based persona ID -> 0-based row.  ID 1 is row 0, ID 300 is row 299."""
        if isinstance(persona_id, bool) or not isinstance(persona_id, (int, np.integer)):
            raise ContractError(f"persona_id must be an integer, got {persona_id!r}")
        if not 1 <= int(persona_id) <= PERSONA_COUNT:
            raise ContractError(f"persona_id {persona_id} outside 1..{PERSONA_COUNT}")
        return int(persona_id) - 1

    def vector(self, persona_id: int) -> np.ndarray:
        return self.embeddings[self.row_index(persona_id)]


def validate_observation(obs: Any) -> np.ndarray:
    array = np.asarray(obs, dtype=np.float32)
    if array.shape != (OBS_DIM_V3_BASE,):
        raise ContractError(f"observation must have shape ({OBS_DIM_V3_BASE},), got {array.shape}")
    if not np.all(np.isfinite(array)):
        raise ContractError("observation contains non-finite values")
    return array


# ---------------------------------------------------------------------------
# Reference scenes
# ---------------------------------------------------------------------------

def _agent(position, last_action=0, repeat=0, novelty=0, needs=None, persona_id=1) -> dict[str, Any]:
    return {
        "position": [int(position[0]), int(position[1])],
        "needs": [float(np.float32(v)) for v in (needs if needs is not None else [0.7] * N_NEEDS_V3)],
        "last_action": int(last_action),
        "repeat_count": int(repeat),
        "novelty_steps": int(novelty),
        "persona_id": int(persona_id),
    }


def _scene(name: str, note: str, time_of_day: int, agents: list[dict[str, Any]]) -> dict[str, Any]:
    return {"name": name, "note": note, "time_of_day": int(time_of_day), "agents": agents}


def _reset_scene(seed: int) -> dict[str, Any]:
    env = MiniInzoiV3Env()
    env.reset(seed=seed)
    return _scene(
        f"initial_reset_seed{seed}",
        f"State straight after reset(seed={seed}): needs 0.7, last action 0, hour 8.",
        env.time_of_day,
        [_agent(env.positions[i], persona_id=pid) for i, pid in enumerate((1, 100, 200, 300))],
    )


def _rollout_scene(seed: int, cycles: int) -> dict[str, Any]:
    """Mid-episode state from a seeded random rollout (realistic needs/counters)."""
    env = MiniInzoiV3Env()
    env.reset(seed=seed)
    rng = np.random.RandomState(seed)
    for _ in range(cycles * N_AGENTS):
        env.step(int(rng.randint(0, N_ACTIONS_V3)))
    return _scene(
        f"rollout_seed{seed}_cycle{cycles}",
        f"State after {cycles} cycles of seeded uniform-random actions (seed={seed}).",
        env.time_of_day,
        [_agent(env.positions[i], env.last_actions[i], env.repeat_counts[i], env.novelty_steps[i],
                env.needs[i], pid) for i, pid in enumerate((17, 124, 125, 241))],
    )


def reference_scenes() -> list[dict[str, Any]]:
    """Named 4-agent scenes covering the cases listed in docs/improvement §2.3."""
    low = [0.0, 0.05, 0.2, 0.35, 0.5, 0.65, 0.8, 1.0]
    scenes = [
        _reset_scene(0),
        _scene("map_corners", "One agent on each grid corner; position normalisation end points.", 12, [
            _agent((0, 0), persona_id=1), _agent((5, 5), persona_id=2),
            _agent((0, 5), persona_id=3), _agent((5, 0), persona_id=4),
        ]),
        _scene("nearest_object_ties",
               "Each agent is equidistant (Manhattan) from two objects; the earlier object in "
               "bed,kitchen,gym,library,desk,sofa,bathroom,park order must win.", 9, [
            _agent((1, 1), persona_id=10),   # bed(0,0) vs desk(2,2)      -> bed
            _agent((2, 3), persona_id=20),   # desk(2,2) vs sofa(3,3)     -> desk
            _agent((0, 4), persona_id=30),   # kitchen(0,5) vs bathroom   -> kitchen
            _agent((5, 1), persona_id=40),   # gym(5,0) vs park(5,2)      -> gym
        ]),
        _scene("neighbour_order_distance_vs_id",
               "Seen from agent 0 the nearest agent is 3 and the farthest is 1, so nearest-first "
               "ordering and fixed index ordering disagree.  Slots 24-32 must be index order "
               "(1,2,3) with absolute coordinates.", 15, [
            _agent((2, 2), last_action=0, persona_id=50),
            _agent((5, 5), last_action=19, persona_id=60),
            _agent((4, 2), last_action=10, persona_id=70),
            _agent((2, 3), last_action=7, persona_id=80),
        ]),
        _scene("all_in_one_cell", "Four agents share a cell: nearby share saturates at 3/4.", 20, [
            _agent((3, 3), needs=low, persona_id=90), _agent((3, 3), needs=low[::-1], persona_id=91),
            _agent((3, 3), needs=[0.0] * 8, persona_id=92), _agent((3, 3), needs=[1.0] * 8, persona_id=93),
        ]),
        _scene("repeat_and_novelty_caps",
               "repeat_count caps at 6 and novelty_steps at 20, so the two normalised slots "
               "diverge after six repeats.", 14, [
            _agent((1, 4), last_action=0, repeat=6, novelty=20, persona_id=110),
            _agent((4, 1), last_action=10, repeat=6, novelty=13, persona_id=120),
            _agent((2, 5), last_action=8, repeat=3, novelty=3, persona_id=130),
            _agent((3, 0), last_action=12, repeat=0, novelty=0, persona_id=140),
        ]),
        _scene("midnight_hour_23", "Last hour of the day: time slot is exactly 1.0.", 23, [
            _agent((0, 2), last_action=4, repeat=2, novelty=2, persona_id=150),
            _agent((1, 0), last_action=4, repeat=5, novelty=5, persona_id=160),
            _agent((4, 4), last_action=13, persona_id=170), _agent((5, 3), last_action=15, persona_id=180),
        ]),
        _scene("midnight_hour_0", "Same placement one hour later: time slot wraps to 0.0.", 0, [
            _agent((0, 2), last_action=4, repeat=3, novelty=3, persona_id=150),
            _agent((1, 0), last_action=4, repeat=6, novelty=6, persona_id=160),
            _agent((4, 4), last_action=13, repeat=1, novelty=1, persona_id=170),
            _agent((5, 3), last_action=15, repeat=1, novelty=1, persona_id=180),
        ]),
        _rollout_scene(7, 37),
    ]

    # Pairs that differ only in agent 0's previous *raw* v3 action.  Each pair is
    # merged into a single UE action by V3ToUE (5/14 -> RestWithOthers,
    # 16/18 -> LeisureOutdoor) or is the socialize pair the flags must separate.
    for first, second in ((5, 14), (6, 7), (16, 18), (4, 13), (17, 19)):
        for action in (first, second):
            scenes.append(_scene(
                f"last_action_pair_{first}_{second}__{action}_{ACTION_NAMES_V3[action]}",
                f"Agent 0's previous raw action is {action} ({ACTION_NAMES_V3[action]}); "
                f"twin scene uses {second if action == first else first}.", 10, [
                    _agent((2, 2), last_action=action, repeat=1, novelty=1, persona_id=201),
                    _agent((2, 3), last_action=action, persona_id=202),
                    _agent((0, 0), last_action=2, persona_id=203),
                    _agent((5, 5), last_action=11, persona_id=204),
                ]))
    return scenes


def build_inputs_document() -> dict[str, Any]:
    return {
        "schema": INPUTS_SCHEMA,
        "observation_version": OBSERVATION_VERSION,
        "source": "research/src/env/mini_inzoi_v3.py::MiniInzoiV3Env._make_obs",
        "grid_size": GRID_SIZE,
        "n_agents": N_AGENTS,
        "n_actions": N_ACTIONS_V3,
        "obs_dim": OBS_DIM_V3_BASE,
        "max_repeat": MAX_REPEAT,
        "max_novel_steps": MAX_NOVEL_STEPS,
        "hours_per_day": 24,
        "need_names": list(NEED_NAMES),
        "action_names": list(ACTION_NAMES_V3),
        "world_objects": [{"name": name, "x": int(x), "y": int(y)} for name, (x, y) in WORLD_OBJECTS.items()],
        "scenes": reference_scenes(),
    }


def validate_scene(scene: dict[str, Any]) -> None:
    agents = scene.get("agents")
    if not isinstance(agents, list) or len(agents) != N_AGENTS:
        raise ContractError(f"scene {scene.get('name')!r}: expected {N_AGENTS} agents")
    if not 0 <= int(scene["time_of_day"]) <= 23:
        raise ContractError(f"scene {scene['name']!r}: time_of_day outside 0..23")
    for agent in agents:
        x, y = agent["position"]
        if not (0 <= x < GRID_SIZE and 0 <= y < GRID_SIZE):
            raise ContractError(f"scene {scene['name']!r}: position {agent['position']} off grid")
        needs = agent["needs"]
        if len(needs) != N_NEEDS_V3 or any(not math.isfinite(v) or not 0.0 <= v <= 1.0 for v in needs):
            raise ContractError(f"scene {scene['name']!r}: needs must be {N_NEEDS_V3} values in [0,1]")
        if not 0 <= agent["last_action"] < N_ACTIONS_V3:
            raise ContractError(f"scene {scene['name']!r}: last_action {agent['last_action']} invalid")
        if not 0 <= agent["repeat_count"] <= MAX_REPEAT:
            raise ContractError(f"scene {scene['name']!r}: repeat_count outside 0..{MAX_REPEAT}")
        if not 0 <= agent["novelty_steps"] <= MAX_NOVEL_STEPS:
            raise ContractError(f"scene {scene['name']!r}: novelty_steps outside 0..{MAX_NOVEL_STEPS}")
        PersonaTable.row_index(agent["persona_id"])


def env_from_scene(scene: dict[str, Any]) -> MiniInzoiV3Env:
    """Instantiate the real environment and overwrite its state with the scene."""
    validate_scene(scene)
    env = MiniInzoiV3Env()
    env.reset(seed=0)
    agents = scene["agents"]
    env.positions = np.asarray([a["position"] for a in agents], dtype=np.int64)
    env.needs = np.asarray([a["needs"] for a in agents], dtype=np.float32)
    env.last_actions = np.asarray([a["last_action"] for a in agents], dtype=np.int64)
    env.repeat_counts = np.asarray([a["repeat_count"] for a in agents], dtype=np.int64)
    env.novelty_steps = np.asarray([a["novelty_steps"] for a in agents], dtype=np.int64)
    env.time_of_day = int(scene["time_of_day"])
    return env


def expected_observations(scene: dict[str, Any]) -> list[dict[str, Any]]:
    """Per-agent expected vector plus the two derived quantities UE must reproduce."""
    env = env_from_scene(scene)
    result = []
    for idx in range(N_AGENTS):
        obs = validate_observation(env._make_obs(idx))
        result.append({
            "obs": [float(v) for v in obs],
            "nearest_object_index": int(env._nearest_affordance_index(idx)),
            "nearby_count": len(env._nearby_agents(idx)),
        })
    return result


__all__ = [
    "CONTINUOUS_INPUT_MAX_ABS_ERROR", "ContractError", "DISCRETE_FIELDS", "EXPECTED_SCHEMA",
    "INPUTS_SCHEMA", "LOGITS_MAX_ABS_ERROR", "OBSERVATION_VERSION", "OBS_FIELD_NAMES",
    "PERSONA_COUNT", "PERSONA_DIM", "PersonaTable", "build_inputs_document", "env_from_scene",
    "expected_observations", "reference_scenes", "sha256_file", "validate_observation",
    "validate_scene",
]
