"""Relax the hands and straighten spun legs in the baked clips, or export them for Unreal. Run in Blender background mode.

    blender -b --factory-startup --python finish.py -- <Player|CitizenA|CitizenB> <curl|export>

`curl` edits Saved/CanalAnim/<name>/<name>_anim.blend in place. `export` writes one
centimetre-scale FBX per clip and the stride speeds to Saved/Canal.
"""
import json
from math import pi, radians
from pathlib import Path
import sys

import bpy
from mathutils import Matrix, Quaternion

SAVED = Path(__file__).resolve().parents[2] / "Saved"
NAME, MODE = sys.argv[sys.argv.index("--") + 1:]
# Degrees per knuckle. The little finger closes the most, as a resting hand does.
CURL = {"Thumb": (6, 10, 8), "Index": (16, 22, 14), "Middle": (20, 26, 16), "Ring": (25, 30, 18), "Pinky": (30, 32, 20)}


def curves(action):
    return [curve for layer in action.layers for strip in layer.strips
            for bag in strip.channelbags for curve in bag.fcurves]


def clips():
    return [action for action in bpy.data.actions if "sca_kind" in action]


def curl(arm):
    bones = arm.data.bones
    poses = {}
    for side, wrist in (("Left", "WristL"), ("Right", "WristR")):
        root = bones[wrist].head_local
        palm = (bones[side + "HandIndex1"].head_local - root).cross(bones[side + "HandPinky1"].head_local - root)
        # With the arms at rest the palms face the body.
        if palm.x * root.x > 0:
            palm.negate()
        for finger, angles in CURL.items():
            for joint, angle in enumerate(angles, 1):
                bone = bones[f"{side}Hand{finger}{joint}"]
                axis = (bone.tail_local - bone.head_local).cross(palm).normalized()
                rest = bone.matrix_local.to_quaternion()
                poses[bone.name] = rest.inverted() @ Quaternion(axis, radians(angle)) @ rest
    for action in clips():
        for curve in curves(action):
            name = curve.data_path.partition('"')[2].partition('"')[0]
            if name in poses and curve.data_path.endswith("rotation_quaternion"):
                for key in curve.keyframe_points:
                    key.co.y = key.handle_left.y = key.handle_right.y = poses[name][curve.array_index]
                curve.update()
    arm.animation_data_create()
    untwist(arm)
    arm.animation_data.action = None
    bpy.ops.wm.save_mainfile()


def untwist(arm):
    """Turn spun legs back to face forward.

    A rest knee that bends slightly backward makes the leg solver roll the whole leg half a
    turn about its own axis. The joints land in the right places but the skin wrings at the
    hip and ankle.
    """
    half_turn = Matrix.Rotation(pi, 4, "Y")
    scene = bpy.context.scene
    for side in "LR":
        thigh, knee, foot = (arm.pose.bones[key + side] for key in ("Thigh", "Knee", "Foot"))
        for action in clips():
            arm.animation_data.action = action
            arm.animation_data.action_slot = action.slots[0]
            scene.frame_set(0)
            if abs(thigh.rotation_quaternion.to_swing_twist("Y")[1]) < pi / 2:
                continue
            previous = {}
            for frame in range(int(action.frame_range[1]) + 1):
                scene.frame_set(frame)
                wanted = [thigh.matrix @ half_turn, knee.matrix @ half_turn, foot.matrix.copy()]
                for bone, matrix in zip((thigh, knee, foot), wanted):
                    bone.matrix = matrix
                    bpy.context.view_layer.update()
                    if bone.name in previous and previous[bone.name].dot(bone.rotation_quaternion) < 0:
                        bone.rotation_quaternion.negate()
                    previous[bone.name] = bone.rotation_quaternion.copy()
                    bone.keyframe_insert("rotation_quaternion", frame=frame)
            print("Untwisted", NAME, action.name, side)


def export(arm):
    out = SAVED / "Canal"
    scene = bpy.context.scene
    for obj in list(scene.objects):
        if obj != arm:
            bpy.data.objects.remove(obj)
    # Match SK_<name>.fbx: centimetre bones under an unscaled armature.
    scene.unit_settings.system = "METRIC"
    scene.unit_settings.scale_length = .01
    scene.render.fps = 30
    arm.scale *= 100
    bpy.context.view_layer.objects.active = arm
    arm.select_set(True)
    bpy.ops.object.transform_apply(location=True, rotation=True, scale=True)
    speeds = {}
    for action in clips():
        for curve in curves(action):
            if curve.data_path.endswith("location"):
                for key in curve.keyframe_points:
                    key.co.y *= 100
                    key.handle_left.y *= 100
                    key.handle_right.y *= 100
                curve.update()
        speeds[action.name] = round(float(action["sca_ground_speed_mps"]) * 100, 2)
    for action in clips():
        arm.animation_data_create()
        arm.animation_data.action = action
        arm.animation_data.action_slot = action.slots[0]
        scene.frame_start, scene.frame_end = (int(frame) for frame in action.frame_range)
        bpy.ops.export_scene.fbx(filepath=str(out / f"A_{NAME}_{action.name}.fbx"), use_selection=True,
                                 object_types={"ARMATURE"}, add_leaf_bones=False, bake_anim=True,
                                 bake_anim_use_all_actions=False, bake_anim_use_nla_strips=False,
                                 bake_anim_use_all_bones=True, bake_anim_force_startend_keying=True,
                                 bake_anim_simplify_factor=0)
        print("Clip", NAME, action.name, scene.frame_end, speeds[action.name])
    (out / f"A_{NAME}.json").write_text(json.dumps(speeds, indent=1))


bpy.ops.wm.open_mainfile(filepath=str(SAVED / f"CanalAnim/{NAME}/{NAME}_anim.blend"))
(armature,) = (o for o in bpy.context.scene.objects if o.type == "ARMATURE")
{"curl": curl, "export": export}[MODE](armature)
