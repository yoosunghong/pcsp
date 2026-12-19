# UE measurement provenance

Status: 2026-12-19. Every number on this page is **quoted from
[`DONE.md`](../../DONE.md)**. The session folders and the portfolio pages that
held the per-run CSV and JSON are excluded by `.gitignore`
(`/research/results/ue_sessions/*_portfolio_*/`, `/ue/cnzoi/docs/portfolio/`,
`/PORTFOLIO.md`) and were not present on the machine that wrote this page, so
nothing here was recomputed from frame logs. Public narrative:
<https://yoosung.dev/ko/projects/pcsp/>.

## Three separate experiments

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

For each run above, a tracked folder needs: the per-run summary CSV, hardware
and driver, build configuration and commit, map, resolution, camera, the exact
command, the aggregation script, and SHA-256 of the raw logs. Until the raw
sessions are recovered, keep the "quoted from DONE.md" label.
