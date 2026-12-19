# Observation contract tests (UE side)

Status: 2026-12-19. **Written, not compiled, not run.** UE 5.8 was not installed
on the machine that made this change. Build `cnzoiEditor Win64 Development` and
run the three tests below before relying on any of it.

Specification, scenes and current numbers:
[`research/docs/integration/observation-contract.md`](../../../../research/docs/integration/observation-contract.md).

## Code

| File | Contents |
| --- | --- |
| `Source/cnzoi/PCSP/Public/Inference/PCSPObservationContract.h` | Three pure encoders over plain structs |
| `Source/cnzoi/PCSP/Private/Inference/PCSPObservationContract.cpp` | Implementation and fixture loader |
| `Source/cnzoi/Tests/PCSPObservationContractTests.cpp` | Automation tests and scene adapters |

| Encoder | What it is |
| --- | --- |
| `BuildReferenceObservation` | v3-base contract, mirrored from `MiniInzoiV3Env._make_obs` |
| `BuildLegacyMassObservation` | What `UPCSPMassSimulationProcessor` sends. The processor now calls this function |
| `BuildLegacyActorObservation` | What `UPCSPObservationComponent::BuildObservation` sends. The component now calls this function |

Moving the two legacy layouts into pure functions is meant to be
behaviour-preserving: the processor and component still gather the same world
state and the arithmetic was copied expression for expression. That claim is
unverified until the project builds and an existing session is replayed.

## Run

```powershell
& "C:\Program Files\Epic Games\UE_5.8\Engine\Binaries\Win64\UnrealEditor-Cmd.exe" "$PWD\cnzoi.uproject" -nullrhi -unattended -nosplash -ExecCmds="Automation RunTests PCSP.ObservationContract; Quit" -log
```

| Test | Passes when |
| --- | --- |
| `PCSP.ObservationContract.ReferenceMatchesPython` | For all 76 rows: slots 11–21 equal the Python vector exactly, other slots within 1e-6, every value finite |
| `PCSP.ObservationContract.RejectsOutOfContractInput` | Agent index, hour, off-grid cell, raw action, counters and NaN/Inf/out-of-range needs are refused with an empty output; the expected-vector file is refused as an input |
| `PCSP.ObservationContract.LegacyPathsDifferenceIsRecorded` | Both legacy encoders are run on every row, the three vectors are written to `Saved/PCSP/ObsContract/ue_observations.json`, and the known differences are still present |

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

1. Build, run the three tests, confirm the transcription against the dump.
2. Keep the raw model index next to the UE action in the Mass intent/history and
   in `FPCSPAsyncInferenceBatchResult`, so slots 20–21 and 24–32 can use it.
3. Decide the city mapping and add it as a versioned observation mode behind a
   console variable that defaults to legacy.
4. Replay one recorded city state through legacy and candidate modes and compare
   per-slot range violations, zero rates and logits before any behaviour run.
