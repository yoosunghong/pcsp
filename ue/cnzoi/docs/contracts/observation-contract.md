# Observation contract tests (UE side)

Status: 2026-12-20. **Built and run on UE 5.9.0 (CL 61469031).** All eight tests
pass, and the UE dump equals the Python transcription exactly (max abs
difference 0 over 76 rows). Extracting the legacy encoders left their
arithmetic bit-identical to the pre-refactor inline code; no session was
replayed, see the fifth test below for what that does and does not cover.

Specification, scenes and current numbers:
[`research/docs/integration/observation-contract.md`](../../../../research/docs/integration/observation-contract.md).

## Code

| File | Contents |
| --- | --- |
| `Source/cnzoi/PCSP/Public/Inference/PCSPObservationContract.h` | Three pure encoders over plain structs |
| `Source/cnzoi/PCSP/Private/Inference/PCSPObservationContract.cpp` | Implementation and fixture loader |
| `Source/cnzoi/Tests/PCSPObservationContractTests.cpp` | Automation tests and scene adapters |
| `Source/cnzoi/Tests/PCSPNNELogitsTests.cpp` | UE NNE logits against the stored ONNX logits |
| `Source/cnzoi/Tests/PCSPCityObservationTests.cpp` | Candidate city encoder `v3_city_2` |

| Encoder | What it is |
| --- | --- |
| `BuildReferenceObservation` | v3-base contract, mirrored from `MiniInzoiV3Env._make_obs` |
| `BuildLegacyMassObservation` | What `UPCSPMassSimulationProcessor` sends. The processor now calls this function |
| `BuildLegacyActorObservation` | What `UPCSPObservationComponent::BuildObservation` sends. The component now calls this function |
| `BuildCityObservation` | Candidate `v3_city_2`, sent by both paths only under `pcsp.ObservationMode 1` |

Moving the two legacy layouts into pure functions is meant to be
behaviour-preserving: the processor and component still gather the same world
state and the arithmetic was copied expression for expression. The arithmetic part
of that claim is now tested (fifth test below). The gathering of world state in
the processor and the component (zone overlap loop, neighbour sort, district
frame) has only been checked by reading the diff.

## Run

```powershell
& "E:\UE\UE_5.9\Engine\Binaries\Win64\UnrealEditor-Cmd.exe" "$PWD\cnzoi.uproject" -nullrhi -unattended -nosplash -ExecCmds="Automation RunTests PCSP.ObservationContract; Quit" -log
```

| Test | Passes when |
| --- | --- |
| `PCSP.ObservationContract.ReferenceMatchesPython` | For all 76 rows: slots 11–21 equal the Python vector exactly, other slots within 1e-6, every value finite |
| `PCSP.ObservationContract.RejectsOutOfContractInput` | Agent index, hour, off-grid cell, raw action, counters and NaN/Inf/out-of-range needs are refused with an empty output; the expected-vector file is refused as an input |
| `PCSP.ObservationContract.LegacyPathsDifferenceIsRecorded` | Both legacy encoders are run on every row, the three vectors are written to `Saved/PCSP/ObsContract/ue_observations.json`, and the known differences are still present |

| `PCSP.ObservationContract.NNELogitsMatchOnnx` | The 76 Python vectors give the stored `logits_onnx` within 1e-3 and the same top-1 through the sync path, `pcsp.PolicyMode 2`, and a 76-row batch in both orders. Writes `Saved/PCSP/ObsContract/logits_ue_nne_vs_onnx.csv`. Measured 2026-12-20: max abs error 0 |

| `PCSP.ObservationContract.LegacyEncodersMatchPreRefactor` | The inline encoder arithmetic from `98d26bc^`, kept in the test with its original operand types, gives the same 33 floats bit for bit as `BuildLegacyMassObservation` / `BuildLegacyActorObservation` over every category × action × run length, edge values (negative, ±Inf, NaN, out-of-range) and 200,000 seeded random inputs per path. Also fails if the inputs did not move every slot the encoder writes. Measured 2026-12-20: 0 differences in 267,680 Mass and 202,362 Actor cases |

| `PCSP.ObservationContract.LoggedObservationRoundTrips` | The `"obs_mode"`/`"obs"` fields written to the trajectory logs parse as JSON and read back to the same float32 values, non-finite values become `null`, a decision row without an observation is byte-identical to the earlier format, and `pcsp.TrajectoryLogObservations` gates recording |

| `PCSP.ObservationContract.CityModeMatchesReferenceOnV3Scenes` | The 76 fixture rows, handed to `BuildCityObservation` the way the runtime would (cell centres, mid-hour, zones for the eight objects plus unmapped zones on top of the agent), give the v3 reference vector bit for bit |

| `PCSP.ObservationContract.CityModeStaysOnV3Support` | 200,000 seeded random city states, including NaN/Inf and out-of-range inputs, 0-3 neighbours and missing raw actions, produce only values v3 training can produce per slot; also pins the quantisers, the zone table, the district frame, padding, the raw repeat counter, `pcsp.ObservationMode` and the alternate log fields |

The fifth test stands in for the planned session replay, which was not possible
(no recorded observation vectors and no pre-refactor binary). It was checked for
sensitivity once by editing the current encoders (run length capped at 19; one
double division done in float): it failed on both, the second by 1 ULP.

The fourth test reads the expected file as input on purpose: it checks the model
runtime, not an encoder. It creates a transient Game world to reach the policy
subsystem and restores `pcsp.PolicyMode` afterwards.

The third test pins today's differences on purpose. When a change closes one,
update the matching expectation in the test and the tables in the research
document in the same commit.

The fixture is read from `../../research/data/obs_contract/` relative to the
project directory. Only `v3_base_scenes.inputs.json` goes into an encoder.

Then, from `research/`:

```powershell
conda run -n pcsp python scripts/compare_obs_contract_ue.py --transcription --dump ../ue/cnzoi/Saved/PCSP/ObsContract/ue_observations.json
```

## Scene adapters

A 4-agent grid scene has to be placed into each legacy encoder. These choices
favour the legacy paths wherever the scene leaves room, so the reported
difference is a lower bound for this scene set.

| Input | Mass | Actor/BT |
| --- | --- | --- |
| Position | unit square = cell ÷ 5 | 6,000 uu square the encoder normalises by |
| Time | hour ÷ 24 × 600 s | same |
| Needs | copied | copied |
| Slots 11–18 source | previous raw action → `ActionFromModelIndex` → `ActionToCategory` | zone only when standing exactly on an object cell, via `ObjectCategory` |
| Nearby | Chebyshev ≤ 1 count, population 4 | same count as `NearbyCount` |
| History | `RepeatRun` = novelty_steps | affinity 0, recency 0 |
| Neighbours | — | other three, nearest first, stable on ties |

`ObjectCategory` (bed→Rest, kitchen→Eat, gym→Exercise, library→Study, desk→Work,
sofa→Leisure, bathroom→Hygiene, park→Observe) is a proposal for the adapter. The
shipped city does not guarantee it.

## Mode switch

`pcsp.ObservationMode` (default 0). 0 sends the legacy vectors exactly as before.
1 sends the candidate `v3_city_2` on both the Mass and the Actor path. Rows are
tagged `"obs_mode":"v3_city_2"`. The candidate is **not adopted** as the
default (decision 2026-12-24): one rendered 600 s run per mode shows no clear
behaviour gain, and changing the default would make earlier UE numbers
legacy-encoding numbers. It stays available as an opt-in mode.

### `v3_city_2`

`v3_city_2` (2026-12-21) replaced `v3_city_1` (2026-12-20). Only slot 19 changed;
see "Slot 19" below. Sessions tagged `v3_city_1` stay readable by the research
scripts but are a different encoding and are not pooled with `v3_city_2`.

The city state is turned into the 4-agent v3 scene "self plus the three nearest
agents" and written with the v3 slot meanings. Every slot is quantised to a
value v3 training can produce.

| Slots | v3 meaning | `v3_city_2` source |
| --- | --- | --- |
| 0-1 | cell / 5 | position in the district frame (bounding box of zone locations) -> 6x6 cell / 5 |
| 2 | hour / 23 | 600 s day -> hour 0..23 / 23 |
| 3-10 | needs | needs clamped to [0,1] |
| 11-18 | one-hot of the Manhattan-nearest object | Manhattan-nearest zone whose category maps to a v3 object; lower object index on a tie; all-zero only if the map has no such zone |
| 19 | nearby agents / 4 | how many of the three neighbours are within `CityNearbyRadius` = 800 uu (Chebyshev, world units) / 4 |
| 20-21 | flags on own previous raw action | raw model index of the previous decision (6, 7, 14 social; 7 respond) |
| 22-23 | repeat / 6, novelty / 20 | run of equal raw indices, capped at 6 and 20 |
| 24-32 | other three agents: cell / 5, cell / 5, raw action / 19 | the three nearest agents in stable order |

Decisions behind the table. The improvement-plan source that was meant to settle
them is not in the repo, so these are the candidate's choices, open to change:

- **Zone table.** Rest=bed, Eat=kitchen, Exercise=gym, Study=library, Work=desk,
  Leisure=sofa, Hygiene=bathroom, Observe=park (`ObjectCategory`). Social, Shop
  and Idle zones have no v3 object and are skipped when looking for the nearest.
- **Neighbours.** The three nearest agents by 2D distance, no distance
  threshold, ties to the lower stable id. Written in stable order (Mass: stable
  index; Actor: actor name), because v3 lists the other agents by index. Fewer
  than three: the rest are written as an agent at cell (0,0) with action 0.
- **No raw action** (first decision, needs fallback, BTOnly): written as 0,
  v3's initial last action. The raw repeat counter follows the v3 rule,
  including comparing the first decision with action 0.
- **Slot 19.** v3 counts the other agents within one cell (Chebyshev). Here one
  v3 cell is mapped to the interaction radius, 800 uu: the default
  `UPCSPSocialContextComponent::PerceptionRadius` and the Mass neighbourhood
  radius the HUD shows. The callers pass each neighbour's Chebyshev world
  distance (`FCityNeighbor::ChebyshevDistance`); unset or NaN counts as far.
  The values stay {0, 0.25, 0.5, 0.75}. The 76-row reference test lays the v3
  scene out with one cell = 800 uu, so it still matches bit for bit.
- **Time.** Hour of the existing 600 s day; the day length is not changed.
- **Async inference.** Unchanged: the vector is built when the request is
  queued. Its age at apply time is `t - obs_t` in the Mass rows.

What the runs show (2026-12-24; details and session IDs in `DONE.md`):

- On the v3 support: 0 of 4,949 city rows off it in two rendered 600 s runs
  (Actor 64, Mass 64, seed 17); every legacy row is off it.
- Slot 19 now takes all four values (Actor 0/0.25/0.5/0.75 = 58/20/4/18%,
  Mass 49/30/14/6%). Under `v3_city_1` it was 0.75 in all 622 rows.
- Cost, rendered, 1,024 Mass: observation build plus the city snapshot is
  36-43 µs per frame in mode 1 against 3-4 µs in mode 0. The linear scan stays;
  no grid buckets are needed at this count.
- The values are on the v3 support slot by slot. The joint distribution is not:
  v3 has four agents and eight fixed objects.

### Comparing the two encodings

`pcsp.TrajectoryLogObservations 2` adds `"obs_alt_mode"` / `"obs_alt"` to each
decision row: the same state through the encoder that was not selected.

```powershell
conda run -n pcsp python tools/run_evaluation.py --axis execution --counts 64 --seeds 17 --seconds 20 --null-rhi --timeout 500 --cvar pcsp.TrajectoryLogObservations=2
```

Then, from `research/`:

```powershell
conda run -n pcsp python scripts/compare_ue_observation_modes.py <session dir> --out results/obs_contract/obs_mode_comparison.json
```

Results are in `DONE.md` and `research/results/obs_contract/`:
`obs_mode_comparison_{legacy,city}_run.json` (`v3_city_1`, headless),
`obs_mode_comparison_city2_run.json` (`v3_city_2`, headless) and
`obs_mode_comparison_600s_rendered.json` (`v3_city_2`, rendered 600 s).
Behaviour per mode: `scripts/compare_ue_obs_mode_behavior.py --legacy <dirs>
--city <dirs>` (`obs_mode_behavior_600s_rendered.json`). Cost per mode:
`scripts/summarize_ue_obs_cost.py <dirs>` (`obs_cost_mass1024_rendered.json`).
