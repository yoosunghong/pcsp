"""Compare UE behaviour between runs driven by different observation encoders.

`compare_ue_observation_modes.py` compares the two encodings of one state. This
script compares what happens when a whole run is driven by one encoder or the
other: same map, seed and length, `pcsp.ObservationMode` 0 (legacy) against 1
(the candidate city encoding). Per tier it reports

  * Actor (`agent_p*.jsonl`): decisions, completed interactions, failed moves and
    the failure rate, reward, the category mix of completed interactions and the
    action mix of decisions;
  * Mass (`mass_trajectories.jsonl`, the sampled agents, plus `mass_stats.jsonl`
    for the whole population): the action and category mix of decisions, the
    needs fallback share (`policy_action_index` -1), routing totals;
  * both tiers: needs at decision time (mean, share of decisions with any need
    under 0.2, mean over the last 100 s) and decisions per 100 s of the 600 s day;

and the Jensen-Shannon divergence (base 2) between the two runs' action and
category mixes. The encoder of each run is read from the rows (`obs_mode`), not
assumed. Rows of different encoders are never pooled into one run.

What it does not do: judge which run is "better". No target distribution exists
for the city; the numbers are what the two encoders lead to.

Usage (from `research/`):
    python scripts/compare_ue_obs_mode_behavior.py --legacy <session dir> [...] \
        --city <session dir> [...] [--out summary.json]
A session dir is searched recursively, so an Evaluation series dir works.
"""
from __future__ import annotations

import argparse
import json
import math
from collections import Counter
from pathlib import Path
from typing import Any, Iterable

ACTION_CATEGORY = {
    "EatQuick": "Eat", "EatSlow": "Eat",
    "RestAlone": "Rest", "RestWithOthers": "Rest",
    "FocusedWork": "Work", "PlanningWork": "Work",
    "DeepStudy": "Study", "CasualLearning": "Study",
    "ExerciseSolo": "Exercise", "ExerciseSocial": "Exercise",
    "HygieneQuick": "Hygiene", "HygieneCareful": "Hygiene",
    "SocializeInitiate": "Social", "SocializeRespond": "Social",
    "LeisureIndoor": "Leisure", "LeisureOutdoor": "Leisure",
    "ShopEssentials": "Shop", "BrowseArea": "Shop",
    "ObserveCrowd": "Observe", "IdleReflect": "Idle",
}
LOW_NEED = 0.2
LATE_WINDOW_S = 100.0
BIN_S = 100.0


def read_jsonl(path: Path) -> Iterable[dict[str, Any]]:
    with path.open("r", encoding="utf-8-sig") as handle:
        for line in handle:
            if line.strip():
                yield json.loads(line)


def share(counter: Counter) -> dict[str, float]:
    total = sum(counter.values())
    return {k: round(v / total, 4) for k, v in sorted(counter.items())} if total else {}


def js_divergence(a: Counter, b: Counter) -> float | None:
    keys = sorted(set(a) | set(b))
    ta, tb = sum(a.values()), sum(b.values())
    if not keys or not ta or not tb:
        return None
    out = 0.0
    for k in keys:
        p, q = a.get(k, 0) / ta, b.get(k, 0) / tb
        m = 0.5 * (p + q)
        out += 0.5 * (p * math.log2(p / m) if p else 0.0) + 0.5 * (q * math.log2(q / m) if q else 0.0)
    return round(out, 4)


def need_summary(rows: list[dict[str, Any]]) -> dict[str, Any]:
    with_needs = [r for r in rows if isinstance(r.get("needs"), list) and len(r["needs"]) == 8]
    if not with_needs:
        return {}
    end = max(r["t"] for r in with_needs)
    late = [r for r in with_needs if r["t"] >= end - LATE_WINDOW_S]
    per_need = [round(sum(r["needs"][i] for r in with_needs) / len(with_needs), 4) for i in range(8)]
    return {
        "rows": len(with_needs),
        "mean_need": round(sum(per_need) / 8, 4),
        "mean_by_need": per_need,
        "share_rows_any_need_below_0_2": round(sum(min(r["needs"]) < LOW_NEED for r in with_needs) / len(with_needs), 4),
        "mean_need_last_100s": round(sum(sum(r["needs"]) / 8 for r in late) / len(late), 4) if late else None,
        "min_need_mean": round(sum(min(r["needs"]) for r in with_needs) / len(with_needs), 4),
    }


def time_bins(rows: list[dict[str, Any]]) -> dict[str, int]:
    bins = Counter(int(r["t"] // BIN_S) for r in rows)
    return {f"{int(b * BIN_S)}-{int((b + 1) * BIN_S)}": n for b, n in sorted(bins.items())}


def collect(sessions: list[Path]) -> dict[str, Any]:
    actor_decisions: list[dict[str, Any]] = []
    actor_interactions = Counter()
    actor_failures = Counter()
    actor_reward = 0.0
    actor_files = 0
    mass_rows: list[dict[str, Any]] = []
    mass_stats = Counter()
    mass_stat_windows = 0
    modes: Counter = Counter()
    policy_modes: Counter = Counter()
    durations: list[float] = []
    for session in sessions:
        for path in sorted(session.rglob("agent_p*.jsonl")):
            actor_files += 1
            end = 0.0
            for row in read_jsonl(path):
                end = max(end, float(row.get("t", 0.0)))
                event = row.get("event")
                if event == "session_start":
                    policy_modes[row.get("policy_mode")] += 1
                elif event == "decision":
                    actor_decisions.append(row)
                    modes[row.get("obs_mode")] += 1
                elif event == "interaction_complete":
                    actor_interactions[row.get("category", "Unknown")] += 1
                    actor_reward += float(row.get("reward", 0.0))
                elif event == "move_failed":
                    actor_failures[str(row.get("failure_reason", "unknown")).split(":", 1)[0]] += 1
            durations.append(end)
        for path in sorted(session.rglob("mass_trajectories.jsonl")):
            for row in read_jsonl(path):
                mass_rows.append(row)
                modes[row.get("obs_mode")] += 1
                durations.append(float(row.get("t", 0.0)))
        for path in sorted(session.rglob("mass_stats.jsonl")):
            for row in read_jsonl(path):
                mass_stat_windows += 1
                for key in ("decisions", "arrivals", "route_moves", "route_blocked", "obs_builds"):
                    mass_stats[key] += int(row.get(key, 0))

    out: dict[str, Any] = {
        "sessions": [s.name for s in sessions],
        "obs_modes": dict(modes),
        "duration_s": round(max(durations), 1) if durations else 0.0,
    }
    # The legacy encoder has one name per path (legacy_actor, legacy_mass);
    # only a group that mixes legacy and city rows, or two city versions, is
    # not comparable.
    legacy = {m for m in modes if str(m).startswith("legacy_")}
    if len(modes) - len(legacy) > 1 or (legacy and len(modes) > len(legacy)):
        out["warning"] = "rows from more than one encoder; do not compare this group"
    if actor_files:
        actions = Counter(r.get("action", "Unknown") for r in actor_decisions)
        interactions = sum(actor_interactions.values())
        failed = sum(actor_failures.values())
        out["actor"] = {
            "agents": actor_files,
            "policy_modes": dict(policy_modes),
            "decisions": len(actor_decisions),
            "interactions": interactions,
            "failed_moves": failed,
            "failure_rate": round(failed / max(1, failed + interactions), 4),
            "failure_reasons": dict(actor_failures),
            "reward_sum": round(actor_reward, 3),
            "interactions_per_agent": round(interactions / actor_files, 3),
            "_actions": actions,
            "_interaction_categories": actor_interactions,
            "action_share": share(actions),
            "interaction_category_share": share(actor_interactions),
            "needs": need_summary(actor_decisions),
            "decisions_per_100s": time_bins(actor_decisions),
        }
    if mass_rows:
        actions = Counter(r.get("action", "Unknown") for r in mass_rows)
        categories = Counter(ACTION_CATEGORY.get(a, "Unknown") for a in (r.get("action") for r in mass_rows))
        fallback = sum(int(r.get("policy_action_index", -1)) < 0 for r in mass_rows)
        out["mass"] = {
            "sampled_agents": len({r.get("stable_index") for r in mass_rows}),
            "sampled_decisions": len(mass_rows),
            "needs_fallback_share": round(fallback / len(mass_rows), 4),
            "population_totals": dict(mass_stats),
            "route_blocked_share": round(mass_stats["route_blocked"] / max(1, mass_stats["route_moves"]), 5),
            "_actions": actions,
            "_categories": categories,
            "action_share": share(actions),
            "decision_category_share": share(categories),
            "needs": need_summary(mass_rows),
            "decisions_per_100s": time_bins(mass_rows),
        }
    return out


def strip_private(group: dict[str, Any]) -> dict[str, Any]:
    return {k: (strip_private(v) if isinstance(v, dict) else v) for k, v in group.items() if not k.startswith("_")}


def main() -> None:
    parser = argparse.ArgumentParser(description=__doc__, formatter_class=argparse.RawDescriptionHelpFormatter)
    parser.add_argument("--legacy", type=Path, nargs="+", required=True)
    parser.add_argument("--city", type=Path, nargs="+", required=True)
    parser.add_argument("--out", type=Path)
    args = parser.parse_args()
    legacy, city = collect(args.legacy), collect(args.city)
    divergence: dict[str, Any] = {}
    if "actor" in legacy and "actor" in city:
        divergence["actor_action_js"] = js_divergence(legacy["actor"]["_actions"], city["actor"]["_actions"])
        divergence["actor_interaction_category_js"] = js_divergence(
            legacy["actor"]["_interaction_categories"], city["actor"]["_interaction_categories"])
    if "mass" in legacy and "mass" in city:
        divergence["mass_action_js"] = js_divergence(legacy["mass"]["_actions"], city["mass"]["_actions"])
        divergence["mass_category_js"] = js_divergence(legacy["mass"]["_categories"], city["mass"]["_categories"])
    summary = {"legacy": strip_private(legacy), "city": strip_private(city), "js_divergence_base2": divergence}
    text = json.dumps(summary, indent=2)
    if args.out:
        args.out.parent.mkdir(parents=True, exist_ok=True)
        args.out.write_text(text + "\n", encoding="utf-8")
    print(text)


if __name__ == "__main__":
    main()
