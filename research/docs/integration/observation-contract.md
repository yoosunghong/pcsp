# v3-base observation and model contract (Python ↔ UE)

Status: 2026-12-20. Python side reproduced and tested. UE side built and run on
UE 5.9.0. The UE numbers below were first produced by a Python transcription of
the UE encoders; the UE dump reproduces them exactly (max abs difference 0 over
76 rows, `results/obs_contract/*_ue_dump.*`), and the UE reference encoder
matches Python with zero error.

The deployed `full` policy reads 33 floats produced by
`src/env/mini_inzoi_v3.py::MiniInzoiV3Env._make_obs` for a 4-agent scene. Copying
the ONNX file to Unreal does not make Unreal describe a situation the same way.
This contract pins the 4-agent case down as data so the difference can be
reproduced and then closed. For the city map there is a candidate encoding,
`v3_city_2` (off by default, not adopted), described in the last section.

## Files

| Path (from `research/`) | Role |
| --- | --- |
| `src/eval/obs_contract.py` | Scene definitions, slot names, validated 300×64 persona table |
| `data/obs_contract/v3_base_scenes.inputs.json` | 19 scenes × 4 agents. The only file an encoder may read |
| `data/obs_contract/v3_base_scenes.expected.json` | Expected 33 floats from the real `_make_obs`, plus 20 logits (PyTorch, ONNX, ONNX with zero persona). Comparison only |
| `scripts/build_obs_contract_fixture.py` | Writes the fixture and the export manifest; `--check` verifies them |
| `scripts/test_obs_contract.py` | Layout, scene coverage, failure inputs, single-vs-batch ONNX |
| `scripts/compare_obs_contract_ue.py` | 33-slot error table and logits change for the UE encoders |
| `results/obs_contract/export_manifest.json` | SHA-256 of checkpoint, raw embeddings, ONNX and persona table (research and UE copies) |
| `results/obs_contract/logits_python_vs_onnx.csv` | 20-output comparison per scene/agent |
| `results/obs_contract/obs_slot_error_python_transcription.csv` | 33-slot error table |
| `results/obs_contract/logits_change_python_transcription.csv` | Logits change when a UE encoder replaces the contract vector |

## Reproduce

From `research/`. The conda environment on this machine is `pcsp`; `AGENTS.md`
calls it `paper`.

```powershell
conda run -n pcsp python scripts/build_obs_contract_fixture.py --check
conda run -n pcsp python scripts/test_obs_contract.py
conda run -n pcsp python scripts/compare_obs_contract_ue.py --transcription
```

After the UE automation test has run (see
[`ue/cnzoi/docs/contracts/observation-contract.md`](../../../ue/cnzoi/docs/contracts/observation-contract.md)):

```powershell
conda run -n pcsp python scripts/compare_obs_contract_ue.py --transcription --dump ../ue/cnzoi/Saved/PCSP/ObsContract/ue_observations.json
```

With both flags the script fails if the transcription and the UE dump differ by
more than 1e-6, or if the UE reference encoder does not reproduce the Python
vectors.

## Slot layout (index from 0)

| Slots | Meaning | Support |
| --- | --- | --- |
| 0–1 | grid x, y ÷ 5 | {0, .2, .4, .6, .8, 1} |
| 2 | hour ÷ 23 | 24 values, hour 23 is exactly 1 |
| 3–10 | hunger, sleep, social, leisure, hygiene, fitness, work, learning | [0, 1] |
| 11–18 | one-hot of the Manhattan-nearest object: bed, kitchen, gym, library, desk, sofa, bathroom, park. Earlier object wins a tie. Never all-zero | {0, 1} |
| 19 | other agents within Chebyshev distance 1, ÷ 4 | {0, .25, .5, .75} |
| 20 | own previous **raw** action ∈ {6, 7, 14} | {0, 1} |
| 21 | own previous raw action = 7 | {0, 1} |
| 22 | repeat_count ÷ 6 (cap 6) | 7 values |
| 23 | novelty_steps ÷ 20 (cap 20) | 21 values |
| 24–32 | the other three agents in fixed index order: absolute x ÷ 5, y ÷ 5, previous raw action ÷ 19 | [0, 1] |

Slots 11–21 are compared exactly; the rest within 1e-6.

## Scenes

19 scenes, 76 agent rows: reset state (seed 0), four corners, four nearest-object
ties, a placement where nearest-first and index order disagree, four agents in
one cell with extreme needs, repeat/novelty caps, hour 23 and hour 0, a seeded
37-cycle rollout, and five twin pairs that differ only in agent 0's previous raw
action — 5/14, 6/7, 16/18, 4/13, 17/19. Four of those pairs are folded into one
UE action by `V3ToUE`; 6/7 is the pair the two social flags must separate.

Persona IDs include 1, 124, 125 and 300 so both ends of the table and the
1,024-NPC replication boundary (`(Index % 300) + 1`) are exercised.

## Results

### Model files

| Check | Result |
| --- | --- |
| UE `active_ablation.txt` | `full` |
| `pcsp_actor_full.onnx` = UE `Models/pcsp_actor.onnx` | SHA-256 `030b21cd…7ce2862`, identical |
| `persona_embeddings_full.json` = UE `Data/persona_embeddings.json` | SHA-256 `c9cb1f7f…84a379d`, identical |
| Persona table | 300 × 64, all finite, 300 distinct rows, row norms 1 ± 1.2e-7 |
| Lineage: `results/pcsp_v3/full/policy.pt` projection of `persona_embeddings_300.npy` vs the table | max abs error 1.7e-7 (ID 1: 4.5e-8, ID 300: 7.4e-8) |
| ID mapping | row = persona_id − 1 |

Rejected by `PersonaTable` / `validate_*` and covered by tests: ID 0, −1, 301,
non-integer IDs; 299 rows; 63 columns; integer dtype; NaN; Inf; header mismatch;
truncated table or row; 32-float observation; NaN observation; raw action 20;
3-agent scene.

### PyTorch → ONNX, 20 logits

76 rows, each with its own persona. Max abs error 4.8e-6 against a proposed
tolerance of 1e-3; no top-1 change. ONNX single-row, 76-row batch and shuffled
batch agree within the same tolerance. The smallest top-1 margin in the set is
0.0093, about 2,000 times the largest error.

The same comparison through UE's NNE runtime (2026-12-20, UE 5.9.0,
`NNERuntimeORTCpu`, test `PCSP.ObservationContract.NNELogitsMatchOnnx`): max abs
error 0 on all 76 rows against the stored `logits_onnx`, for the shipped sync
path, for `pcsp.PolicyMode 2` against `logits_onnx_zero_persona`, and for one
dynamic 76-row batch in fixture order and in reverse order. No top-1 change.
Per-row table: `results/obs_contract/logits_ue_nne_vs_onnx.csv`. The inputs are
the Python observation vectors, so this covers the model runtime only, on one
machine and one CPU; it says nothing about the UE encoders.

### UE encoders vs the contract (Python transcription, 76 rows)

The scene is placed into each UE encoder as favourably as the data allows; the
adapter choices are listed in the UE document.

| | Actor/BT encoder | Mass encoder |
| --- | --- | --- |
| Slots that differ | 23 of 33 | 19 of 33 |
| Matching slots | 0–1, 3–10 | 0–1, 3–10, 19, 21–23 |
| Values outside [0, 1] | 206 | 0 |
| Max abs logit change | 10.44 | 5.97 |
| Median abs logit change | 3.69 | 3.19 |
| Mean JS divergence, base 2, T = 1 | 0.256 bits | 0.204 bits |
| Top-1 action changed | 31 / 76 (40.8%) | 30 / 76 (39.5%) |

Per-slot causes:

| Slot | Actor/BT | Mass |
| --- | --- | --- |
| 2 | 600 s day phase, hour ÷ 24 instead of ÷ 23 | same |
| 11–18 | category of the overlapped zone in UE order (Eat first), all-zero outside a zone | category of the previous intent, UE order |
| 19 | count ÷ 10 | matches at population 4; depends on population elsewhere |
| 20–21 | mean affinity, recency | UE action after `V3ToUE`, so raw nap (5) reads as social |
| 22–23 | sin/cos of an 1,800 s cycle, can be negative | match when run length = novelty_steps |
| 24–32 | nearest three, relative coordinates in [−1, 1], action 0 | all zero |

The top-1 rates measure how far the 4-agent situation description moves, with
the persona held fixed. They are not a behaviour-quality measurement and do not
transfer to the 1,024-NPC city, where no 4-agent scene exists.

## What this does not cover

- A replayed session. Extracting the legacy encoders was checked instead by a
  bit-level comparison with the pre-refactor arithmetic (UE test
  `PCSP.ObservationContract.LegacyEncodersMatchPreRefactor`, 0 differences,
  2026-12-20). How the runtime gathers world state before encoding is not
  covered by that test.
- Whether the candidate city mapping below gives better behaviour. One
  rendered 600 s run per mode (one seed) shows no clear gain or loss.
- Needs initial values, decay and restore amounts, and time units across the
  three paths.
- The default runtime observation. Both paths still send the legacy vector
  unless `pcsp.ObservationMode 1` is set.

## Candidate city encoding `v3_city_2` (2026-12-24; `v3_city_1` 2026-12-20)

UE `pcsp.ObservationMode 1` turns a city state into the v3 scene "self plus the
three nearest agents" and writes it with the v3 slot meanings, quantising every
slot to a value `_make_obs` can produce (6x6 cells, hour 0..23, raw action
indices, the Manhattan-nearest zone that maps to one of the eight objects).
The slot table and the design choices are in
`ue/cnzoi/docs/contracts/observation-contract.md`.

`v3_city_2` differs from `v3_city_1` only in slot 19: the number of the three
neighbours within 800 uu (Chebyshev world distance) instead of within one 6x6
cell, divided by 4. Under `v3_city_1` the slot was 0.75 in all 622 rows.

What is established:

- On the 76 fixture rows it equals the v3 reference vector bit for bit (UE test
  `CityModeMatchesReferenceOnV3Scenes`).
- Every city-encoded row seen so far lies on the v3 per-slot support and every
  legacy row lies off it: 622 `v3_city_1` rows (headless, 20 s), 231
  `v3_city_2` rows (headless, 20 s) and 4,949 `v3_city_2` rows (rendered,
  600 s, 64 Actor + 64 Mass, seed 17)
  (`scripts/compare_ue_observation_modes.py`,
  `results/obs_contract/obs_mode_comparison_*.json`).
- With state and persona held fixed, switching the encoding changes the top-1
  action in 28-57% of rows.
- Cost: about 40 µs per frame more at 1,024 Mass, rendered
  (`results/obs_contract/obs_cost_mass1024_rendered.json`).
- Behaviour over one 600 s day, seed 17
  (`scripts/compare_ue_obs_mode_behavior.py`,
  `results/obs_contract/obs_mode_behavior_600s_rendered.json`): mean need about
  equal, Actor failed-move rate 27.9% to 25.1%, Actor reward -8%, less Rest and
  more Social; JS divergence of the action distributions 0.04-0.05. Persona
  balanced accuracy (`scripts/evaluate_ue_behavior_tiers.py`,
  `results/obs_contract/behavior_tiers_600s/`): Actor 0.43 to 0.44, Mass 0.36
  to 0.51 (16 personas).

What is not:

- A behaviour gain across seeds. Only one seed per mode was run.
- The joint distribution. Only per-slot support matches; v3 never saw a crowd or
  more than eight objects.
- Retraining. None was done; the deployed checkpoint is unchanged.

Decision (2026-12-24): not adopted as the default. The UE runtime still sends
the legacy vectors unless `pcsp.ObservationMode 1` is set. A session run in this
mode tags its rows `"obs_mode":"v3_city_2"` (or `"v3_city_1"` before
2026-12-24) and must not be pooled with legacy sessions.
