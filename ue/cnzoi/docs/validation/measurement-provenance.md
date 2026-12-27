# UE measurement provenance

Status: 2026-12-27. The UE 5.9 baselines below are computed from sessions whose
summary, environment, commands and hashes are tracked. Every other performance
number on this page is **quoted from [`DONE.md`](../../DONE.md)**. The session folders and the portfolio pages that
held the per-run CSV and JSON are excluded by `.gitignore`
(`/research/results/ue_sessions/*_portfolio_*/`, `/ue/cnzoi/docs/portfolio/`,
`/PORTFOLIO.md`) and were not present on the machine that wrote this page, so
nothing here was recomputed from frame logs. Public narrative:
<https://yoosung.dev/ko/projects/pcsp/>.

## UE 5.9 scaling baseline (2026-12-27, current)

Quote this one. It repeats the 2026-12-25 matrix below with a build that also
logs unclamped frame times (`wall_ms`), so p95 and p99 are real values, not a
400 ms lower bound. Tracked in
[`scaling_ue59_uncapped_20261227/`](../../../../research/results/ue_sessions/scaling_ue59_uncapped_20261227/).
Commit `62958f5`, built in a separate worktree; all other conditions are those
of 2026-12-25. 24 of 24 attempts accepted, background CPU 14 to 20%. Mean ±
population SD over three seeds; percentiles are over all frames after warm-up,
averaged over the seeds.

| NPCs | Actor mean ms | Mass mean ms | Ratio | Actor p95 / p99 | Mass p95 / p99 |
| ---: | ---: | ---: | ---: | ---: | ---: |
| 128 | 17.57 ± 0.13 | 5.12 ± 0.03 | 3.4× | 23.1 / 27.8 | 6.5 / 7.9 |
| 256 | 37.52 ± 0.26 | 5.88 ± 0.02 | 6.4× | 58.5 / 73.3 | 7.8 / 9.5 |
| 512 | 100.47 ± 0.92 | 7.44 ± 0.04 | 13.5× | 184.8 / 376.0 | 10.9 / 12.8 |
| 1,024 | 370.66 ± 1.30 | 15.21 ± 0.14 | 24.4× | 525.3 / 568.8 | 22.3 / 25.6 |

### Where the Actor time goes at 1,024 NPCs

About 56% of the gap to Mass is one function, not the Actor representation.
`UPCSPSocialContextComponent::RefreshSummary` makes every agent iterate over
every actor in the world (`PCSP_Spatial_SocialRefresh_Legacy`).

| Actor, 1,024 NPCs, seeds 0/1/2 | Mean ms | p50 | p95 | Ratio to Mass |
| --- | ---: | ---: | ---: | ---: |
| `pcsp.AsyncSpatialQueries 0`, the default at the time | 370.66 ± 1.30 | 486.5 | 525.3 | 24.4× |
| `pcsp.AsyncSpatialQueries 1`, before the fix (superseded) | 172.89 ± 0.27 | 160.0 | 193.8 | 11.4× |
| `pcsp.AsyncSpatialQueries 1`, fixed grid (`f817169`) | 164.07 ± 3.99 | 156.5 | 186.3 | 10.8× |

- First two rows: same binary, map and seeds; only that CVar differs. Tracked in
  [`scaling_ue59_async_spatial_20261227/`](../../../../research/results/ue_sessions/scaling_ue59_async_spatial_20261227/).
  The CVar also replaces the neighbour scan in the observation build and moves
  work to worker threads. The default runs were made up to 70 minutes earlier,
  not interleaved with these.
- Quote the fixed row: the earlier grid lost neighbour input (next section).
  Tracked in [`scaling_ue59_async_spatial_fixed_20261227/`](../../../../research/results/ue_sessions/scaling_ue59_async_spatial_fixed_20261227/).
  It was measured about 14 hours after the other rows. A run with the option off right after
  it (seed 0, [`scaling_ue59_default_control_20261227/`](../../../../research/results/ue_sessions/scaling_ue59_default_control_20261227/))
  took 360.63 ms, 3% below the 370.66 ms mean, so the option makes the frame
  about 2.2× faster. The difference to the unfixed grid is not evidence that the
  fix is faster. Mass was not repeated.
- The CVar has been 1 by default since 2026-12-27. All Actor results measured
  before that, including the table at the top, used 0; pass
  `--extra-cvars "pcsp.AsyncSpatialQueries 0"` to reproduce them.
- With the scan gone, Actor is still 10.8× Mass. The remaining frame is mostly
  animation, Control Rig and character movement of 1,024 skeletal characters.

### Behaviour with `pcsp.AsyncSpatialQueries 1`

Before commit `f817169` the grid looked for the three nearest neighbours only in the 3 × 3 cells (800 cm)
around an agent. The legacy scan has no range limit. An agent with fewer than
three others nearby therefore got zeros in `obs[24:33]`. The fix falls back to
all agents when those cells do not settle the list, and ranks eight candidates
by their current positions when the observation is built.

At every decision of a run with the CVar on, a temporary diagnostic also built
the legacy input. Both inputs went through the same ONNX policy, and the action
was drawn with the same random numbers:

| Actors | Neighbour missing, before → after | Different action, before → after | Legacy's own staleness, for scale |
| ---: | ---: | ---: | ---: |
| 128 | 67.1% → 0% | 19.2% → 0.4% | 0.4% |
| 256 | not tested → 0% | not tested → 0.6% | 0.9% |
| 512 | 6.3% → 0% | 4.9% → 1.0% | 1.0% |
| 1,024 | 3.4% → 0% | 3.6% → 0.9% | 0.7% |

- 2,747 to 5,583 decisions per cell. The last column is the share of actions that
  change when the legacy path's nearby count, up to 0.5 s old, is made current.
- What remains after the fix is almost only that nearby count, read from a
  snapshot. The three neighbours are identical in 97.9% (1,024) to 100% (128,
  256) of decisions.
- Whole-run action shares, on against off, same seeds: before the fix 128 Actors
  shifted in the same direction in all 6 seeds (exact paired sign-flip p = 0.031).
  After it no shift was detected at any count (p = 0.25 to 1.0). Three seeds at
  256 and above cannot give a p below 0.25, so this is not proof of equality.
- 60 s runs with a fixed timestep (30, 20 and 6 FPS for 128, 512 and 1,024), so
  frame speed does not change simulated time. 256 used 30 FPS. The city
  observation mode was not tested. For 128, 512 and 1,024 the CVar-off runs were
  made once, before the fix, which does not touch that path.
- Tracked in [`async_spatial_behavior_20261227/`](../../../../research/results/ue_sessions/async_spatial_behavior_20261227/):
  reports, manifests and hashes before and after, scripts and the diagnostic patch, which is not in
  the source tree.

### Unreal Insights captures

[`insights_ue59_20261227/`](../../../../research/results/ue_sessions/insights_ue59_20261227/):
overview and four single frames per path, timer statistics and `manifest.json`
(commands, trace SHA-256). 1,024 NPCs, seed 0, one run per path. The `.utrace`
files are local only. Tracing adds overhead: use these for shares, not for
milliseconds.

- [`actor_1024_frame4.png`](../../../../research/results/ue_sessions/insights_ue59_20261227/actor_1024_frame4.png):
  a frame with the scan, 517 ms, of which 378.5 ms (73%) is the scan.
- [`actor_1024_frame1.png`](../../../../research/results/ue_sessions/insights_ue59_20261227/actor_1024_frame1.png):
  a frame without it, 154 ms.
- Over the whole Actor recording, start-up included, the scan is 34.7 s of
  60.3 s game-thread time (57.5%), policy inference 0.08 s.
- Mass averages 14.5 ms per frame: `PCSPMassSpawner` (instance updates) 4.0 ms,
  `PCSP_Mass_Execute` 2.4 ms, of which policy inference 0.3 ms.

Memory per NPC was not measured.

## First UE 5.9 baseline (2026-12-25, superseded)

Tracked in [`scaling_ue59_20261225/`](../../../../research/results/ue_sessions/scaling_ue59_20261225/):
`per_run.csv`, `summary.csv`, `environment.json` (engine, GPU and driver, module
and model SHA-256, commit), `manifest.json` (exact command and background load of
every attempt) and `raw_sha256.txt`. Raw sessions are only in the local
`Saved/PCSP/Logs`. Driver: [`tools/run_scaling_benchmark.py`](../../tools/run_scaling_benchmark.py).

Conditions: UE 5.9.0 editor binary with `-game`, Development, commit `7a90958`,
Ryzen 5 5600X, RTX 3070 Ti 8 GB, Portfolio map, default camera, visible 800×450,
60 s, 5 s warm-up, seeds 0/1/2, same four CVars as below. Mean ± population SD
over three seeds.

| NPCs | Actor mean ms (wall clock) | Mass mean ms (wall clock) | Ratio | Actor window-p95 | Mass window-p95 |
| ---: | ---: | ---: | ---: | ---: | ---: |
| 128 | 17.32 ± 0.20 | 5.12 ± 0.06 | 3.4× | 26.9 | 6.0 |
| 256 | 38.10 ± 0.92 | 5.89 ± 0.10 | 6.5× | 84.6 ± 14.5 | 7.4 |
| 512 | 101.33 ± 0.13 | 7.45 ± 0.01 | 13.6× | 400 (cap) | 11.8 |
| 1,024 | 360.07 ± 1.82 | 15.76 ± 0.65 | 22.9× | 400 (cap) | 25.2 |

At 1,024 Mass NPCs: arrivals 3.98 ± 0.07 per NPC per minute (interaction starts),
Mass policy mean 103.4 ± 4.2 µs. The Mass half is also the all-Mass benchmark.

Limits:

- Means are wall clock. `frame_stats.jsonl` caps each frame at 400 ms, so its
  Actor mean at 1,024 is only 289.9 ms. Actor p95 at 512 and 1,024 is a lower
  bound.
- Not a clean machine. Other processes used 13 to 20% of the CPU during accepted
  runs (the figure includes kernel and compositor work for the game). Runs above
  20% were discarded and repeated: 6 of 30 attempts. Per-run load is in
  `per_run.csv`.
- **Not a before/after comparison with the 5.8 rows below.** The representation
  (animated ISM now, static HISM on 2026-09-02) and code changed, and the 5.8
  hardware was not recorded; `DONE.md` mentions a 4 GB GPU at that time. The
  change cannot be assigned to the engine.
- The ratio is the whole execution path, not Behavior Tree cost or model speed.

## Three separate experiments (UE 5.8, quoted)

These are three different runs under three different conditions. Do not combine
the favourable part of each into one sentence.

| Run | Conditions | Reported result | Limits |
| --- | --- | --- | --- |
| 2026-09-02 all-Mass benchmark | Portfolio map, Mass only (0 Actor NPCs), static HISM, visible 800×450, 128/256/512/1,024 × seeds 0/1/2 × 60 s, `t.IdleWhenNotForeground=0`, `Slate.bAllowThrottling=0`, `r.VSync=0`, `t.MaxFPS=0` | At 1,024: frame mean 28.42 ± 0.17 ms, window-p95 aggregate 34.14 ± 0.11 ms, arrivals 4.76 ± 0.06 per NPC per minute, Mass policy mean 178.8 ± 0.6 µs | An arrival is the start of an interaction, not a completed one. Not the performance of the current 1080p package. |
| 2026-09-06 matched Actor+PCSP vs Mass+PCSP | Portfolio map, visible 800×450, 128/256/512/1,024 × 2 paths × seeds 0/1/2, 60 s wall clock, 5 s telemetry warm-up | At 1,024: Actor 309.445 ms, Mass 62.343 ms mean, ratio 4.96×. Mass window-p95 67.751 ms. Actor window-p95 at 512 and 1,024 reached the 400 ms telemetry cap | Whole execution path difference. No basis to split it into Behavior Tree cost or model speed-up. |
| 2026-09-06 live HUD capture | 1,024 Mass NPCs, 1920×1080, seed 17, VSync off, FPS cap 0, 5 s warm-up, 30 s window | PCSP 13.97 FPS, p95 171.66 ms; Needs heuristic 16.26 FPS, p95 137.10 ms; No Persona 5.96 FPS, p95 197.47 ms | One seed. First run followed a PSO/DDC rebuild; the third showed a 413 MB video-memory-over-budget warning after repeated map travel. Demonstration only. |

`DONE.md` anchors: "Wide Portfolio Rebuild And All-Mass Benchmark" (2026-09-02),
"Matched Actor+PCSP versus Mass+PCSP scaling comparison" (2026-09-06),
"Runtime inspection, live comparison, and validation pages" (2026-09-06).

## Tier behaviour audit

[`research/results/ue_sessions/tier_behavior_full_multiseed_20260901/summary.json`](../../../../research/results/ue_sessions/tier_behavior_full_multiseed_20260901/summary.json)
is tracked. Three HybridPCSP runs compared 16 Actor and 16 Mass personas each.
Trait-prediction agreement averages 0.679; balanced accuracy is 0.498 (Actor)
and 0.450 (Mass). Agreement answers "do the two tiers get the same prediction",
accuracy answers "is the prediction right". Two tiers that are wrong in the same
way still agree. This result does not support a claim that personality is
preserved across 1,024 NPCs.

## To make these reproducible

The 5.9 baseline has this. For each quoted 5.8 run, a tracked folder needs: the per-run summary CSV, hardware
and driver, build configuration and commit, map, resolution, camera, the exact
command, the aggregation script, and SHA-256 of the raw logs. Until the raw
sessions are recovered, keep the "quoted from DONE.md" label.
