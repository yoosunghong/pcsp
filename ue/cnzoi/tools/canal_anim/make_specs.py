"""Write the Canal locomotion specs for sca_build.py.

Lengths are in hip heights (H) and angles in degrees, so one description fits
all three bodies. Usage: python make_specs.py <Player|CitizenA|CitizenB> <outdir>
"""
import json
import sys
from pathlib import Path

FPS = 30

# stride = half foot excursion on the ground, cadence = frames per two steps,
# low = how far the hips sink at mid stance. Too low and the walk reads as a crouch.
CAST = {
    "Player": dict(
        walk=dict(frames=28, stride=.30, sway=.022, bounce=.05, yaw=6.5, arm=19, lean=2.5, lift=.075, toe=48),
        run=dict(frames=18, stride=.35, duty=.34, bounce=.05, yaw=9, arm=34, lean=11, lift=.30, elbow=78),
        chest=-3, head=-3, raise_=-14, narrow=0),
    # The long skirt is skinned to the thighs, so the stride stays short and neat.
    "CitizenA": dict(
        walk=dict(frames=28, stride=.25, sway=.018, bounce=.028, low=.018, yaw=5, arm=12, elbow=(20, 10), lean=2, lift=.06, toe=40),
        run=dict(frames=22, stride=.31, duty=.42, bounce=.04, yaw=6, arm=22, lean=7, lift=.17, elbow=62),
        chest=1, head=2, raise_=-12, narrow=0),
    "CitizenB": dict(
        walk=dict(frames=30, stride=.28, sway=.022, bounce=.034, low=.014, yaw=6, arm=17, elbow=(14, 8), lean=1.5, lift=.07, toe=46),
        run=dict(frames=22, stride=.33, duty=.40, bounce=.05, yaw=7, arm=27, lean=8, lift=.21, elbow=68),
        chest=-2, head=-2, raise_=-19, narrow=.03),
}


def foot(phase, n, duty, stride, heel, toe, lift, run, lat):
    """One foot cycle from its contact frame. Returns [frame, [lat, fwd, up, pitch], ease] keys."""
    stance = duty * n
    swing = n - stance
    keys = []
    samples = 12
    # Extra samples beside each end confine the eased tangent to a sliver of the stance.
    for u in sorted({i / samples for i in range(samples + 1)} | {1 / 48, 47 / 48}):
        if run:
            # Mid-foot strike, then the heel peels off through the push.
            pitch = heel * max(0, 1 - u / .12) - toe * max(0, (u - .30) / .70) ** 1.4
        else:
            # Heel strike, flat foot, then roll over the ball.
            pitch = heel * max(0, 1 - u / .14) ** 1.5 - toe * max(0, (u - .52) / .48) ** 1.7
        # Flat tangents at both ends keep the foot from dipping under the ground.
        keys.append([phase + u * stance, [lat, stride * (1 - 2 * u), 0, pitch], 1 if u in (0, 1) else 0])
    if run:
        # The heel kicks up behind, then the knee drives the foot through.
        rest = [(.22, -.78, .78, -toe * 1.05), (.48, -.18, 1., -toe * .55), (.74, .62, .62, -6), (.90, .96, .24, heel * .6)]
    else:
        rest = [(.20, -.70, .62, -toe * .92), (.45, -.06, 1., -toe * .36), (.72, .66, .66, heel * .35),
                (.90, .97, .30, heel * .95)]
    for u, x, up, pitch in rest:
        keys.append([phase + stance + u * swing, [lat, stride * x, lift * up, pitch], 0])
    wrapped = {}
    for frame, value, ease in keys:
        wrapped[round(frame % n, 4)] = [round(frame % n, 4), value, ease]
    return sorted(wrapped.values())


def gait(name, p, body, run):
    n = p["frames"]
    duty = p.get("duty", .60)
    stride = p["stride"]
    yaw, arm, lean, bounce = p["yaw"], p["arm"], p["lean"], p["bounce"]
    # The pelvis rides ahead of the feet, so the foot lands under the body rather than far in front.
    lead = 0 if run else .02
    low = .125 if run else p.get("low", .042)
    ch = {key: [] for key in ("hips.pos", "hips.pos+sway", "hips.rot", "spine.rot", "head.rot",
                              "arm_L", "arm_R", "elbow_L", "elbow_R", "hand_L", "hand_R")}
    for half, side in ((0, 1), (n / 2, -1)):
        if run:
            # Lowest over the bent standing leg, highest in mid flight.
            ch["hips.pos"] += [[half + n * .17, [0, lead, -low - bounce], 1],
                               [half + n * .42, [0, lead, -low + bounce], 1]]
            ch["hips.pos+sway"] += [[half + n * .10, [.012 * side, 0, 0], 1]]
            ch["hips.rot"] += [[half, [lean * .35, 0, -yaw * side], 1],
                               [half + n * .12, [lean * .35, -2.5 * side, -yaw * .55 * side], 0]]
            ch["spine.rot"] += [[half, [lean, 0, yaw * 1.5 * side], 1],
                                [half + n * .12, [lean + 3, 2 * side, yaw * .9 * side], 0]]
            ch["head.rot"] += [[half, [body["head"] - 2, 0, -yaw * .35 * side], 1],
                               [half + n * .14, [body["head"] + 1.5, -.8 * side, 0], 1]]
        else:
            # An inverted pendulum: lowest with both feet down, highest over the standing leg.
            ch["hips.pos"] += [[half + n * .08, [0, lead, -low - bounce], 1],
                               [half + n * .29, [0, lead, -low], 1]]
            ch["hips.pos+sway"] += [[half + n * .27, [p["sway"] * side, 0, 0], 1]]
            # The free hip drops while the pelvis turns toward the leading leg.
            ch["hips.rot"] += [[half, [lean * .3, .6 * side, -yaw * side], 1],
                               [half + n * .26, [lean * .3, -3.2 * side, 0], 0]]
            ch["spine.rot"] += [[half, [lean + body["chest"], -.4 * side, yaw * 1.45 * side], 1],
                                [half + n * .26, [lean + body["chest"] + 1.2, 2.6 * side, 0], 0]]
            ch["head.rot"] += [[half, [body["head"], 0, -yaw * .3 * side], 1],
                               [half + n * .12, [body["head"] + 1.6, -.6 * side, 0], 1]]
        for key, sign in (("L", -1), ("R", 1)):
            forward = sign * side > 0
            if run:
                swing = arm * 1.05 if forward else -arm * .9
                elbow = p["elbow"] + (16 if forward else -10)
            else:
                # The hand travels a little farther forward than back and the elbow opens behind.
                swing = arm * 1.08 if forward else -arm * .82
                elbow = p.get("elbow", (30, 12))[0 if forward else 1]
            ch["arm_" + key].append([half, [swing, body["raise_"] + (5 if run else 0), 0], 1])
            ch["elbow_" + key].append([half, [elbow], 1])
            ch["hand_" + key].append([half, [7 if forward else -5], 1])
    heel = 5 if run else 17
    toe = 55 if run else p["toe"]
    # Feet that rest wide apart step closer to the line of travel.
    ch["foot_L"] = foot(0, n, duty, stride, heel, toe, p["lift"], run, -body["narrow"])
    ch["foot_R"] = foot(n / 2, n, duty, stride, heel, toe, p["lift"], run, body["narrow"])
    for keys in ch.values():
        keys.sort(key=lambda key: key[0])
    speed = 2 * stride / (duty * n / FPS)
    return {
        "name": name, "frames": n, "loop": True, "kind": "loop", "ground_speed_H": speed,
        # Feet stay on their own tracks and the knees face forward.
        "leg_spread_gain": 0, "knee_out": .05, "foot_track_lock": True, "arm_tuck_deg": 14 if run else 0,
        "events": {"contact_L": [0], "contact_R": [n // 2], "duty": duty},
        # Chest, arms and hands follow the pelvis in turn.
        "delays": {"spine.rot": 1, "head.rot": 2, "arm_L": 2, "arm_R": 2, "elbow_L": 3, "elbow_R": 3,
                   "hand_L": 5, "hand_R": 5},
        "channels": ch,
    }


def main():
    name, out = sys.argv[1], Path(sys.argv[2])
    out.mkdir(parents=True, exist_ok=True)
    body = CAST[name]
    for clip, run in (("Walk", False), ("Run", True)):
        spec = gait(clip, body[clip.lower()], body, run)
        (out / f"{clip}.json").write_text(json.dumps(spec, indent=1))
        print(name, clip, spec["frames"], "frames", round(spec["ground_speed_H"], 3), "H/s")


main()
