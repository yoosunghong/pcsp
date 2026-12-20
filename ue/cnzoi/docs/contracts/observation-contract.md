# Observation contract tests (UE side)

Status: 2026-12-20. **Built and run on UE 5.9.0 (CL 61469031).** All six tests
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

| Encoder | What it is |
| --- | --- |
| `BuildReferenceObservation` | v3-base contract, mirrored from `MiniInzoiV3Env._make_obs` |
| `BuildLegacyMassObservation` | What `UPCSPMassSimulationProcessor` sends. The processor now calls this function |
| `BuildLegacyActorObservation` | What `UPCSPObservationComponent::BuildObservation` sends. The component now calls this function |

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

There is none yet. Both runtime paths send the legacy vector, exactly as before.
`BuildReferenceObservation` is callable but nothing in the runtime calls it,
because the city has no 4-agent scene to feed it: the zone ↔ object table, the
choice of three neighbours, and raw-action retention through the async result
path are undecided. Adding a console variable before those exist would only
create a switch with nothing behind it.

Next, in order:

1. Done 2026-12-20: built, three tests pass, transcription equals the dump.
2. Done 2026-12-20: the raw model index is kept next to the UE action in
   `FPCSPMassIntentFragment`, `FPCSPMassHistoryFragment` and the HUD snapshot
   (`FPCSPAsyncInferenceResult::PolicyActionIndex` already carried it). It is
   stored only; no encoder reads it, so slots 20–21 and 24–32 are unchanged.
   Covered by `PCSP.Mass.HudHistoryRing`.
3. Decide the city mapping and add it as a versioned observation mode behind a
   console variable that defaults to legacy.
4. Replay one recorded city state through legacy and candidate modes and compare
   per-slot range violations, zero rates and logits before any behaviour run.
