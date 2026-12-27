"""Prepare the three supplied skinned FBXs for Canal. Run in Blender background mode."""
from math import radians
from pathlib import Path
import sys

import bpy
from mathutils import Matrix, geometry

HERE = Path(__file__).resolve().parent
sys.path.insert(0, str(HERE))
from canal_proxy import export_proxy

OUT = HERE.parent / "Saved/Canal"
OUT.mkdir(parents=True, exist_ok=True)
SOURCE = Path(sys.argv[sys.argv.index("--")+1]) if "--" in sys.argv else Path.home() / "Downloads"

# Height to crown, in centimetres. The input meshes are one unit tall.
CAST = [
    ("Player", "pcsp_maincharacter", 174, 18),
    ("CitizenA", "pcsp_civil_1", 168, 14),
    ("CitizenB", "pcsp_civil_2", 182, 10),
]


def separate_feet(arm, body):
    """Give each boot to its own leg. The supplied skins bind some sole and toe
    vertices to the other foot, which stretches them across every stride."""
    def chain(side):
        joints = [arm.matrix_world @ arm.data.bones[key].head_local for key in ("Foot"+side, "Toe"+side)]
        return joints + [arm.matrix_world @ arm.data.bones["Toe"+side].tail_local]

    def distance(point, joints):
        return min((point - geometry.intersect_point_line(point, a, b)[0]).length
                   if 0 < geometry.intersect_point_line(point, a, b)[1] < 1
                   else min((point-a).length, (point-b).length) for a, b in zip(joints, joints[1:]))

    chains = {side: chain(side) for side in "LR"}
    groups = {key+side: body.vertex_groups[key+side] for key in ("Foot", "Toe") for side in "LR"}
    moved = 0
    for vertex in body.data.vertices:
        point = body.matrix_world @ vertex.co
        own = min("LR", key=lambda side: distance(point, chains[side]))
        other = "R" if own == "L" else "L"
        for key in ("Foot", "Toe"):
            stray = next((g.weight for g in vertex.groups if g.group == groups[key+other].index), 0)
            if stray:
                groups[key+other].remove([vertex.index])
                groups[key+own].add([vertex.index], stray, "ADD")
                moved += 1
    print("Feet", body.name, moved)


def prepare(name, folder, height, relax):
    bpy.ops.wm.read_factory_settings(use_empty=True)
    (fbx,) = (SOURCE / folder).glob("*.fbx")
    (jpg,) = fbx.with_suffix(".fbm").glob("*.jpg")
    bpy.ops.import_scene.fbx(filepath=str(fbx))
    scene = bpy.context.scene
    (arm,) = (o for o in scene.objects if o.type == "ARMATURE")
    (body,) = (o for o in scene.objects if o.type == "MESH")
    body.name = name
    assert body.parent == arm and body.data.uv_layers.active
    aliases = {"Hips": "Hips", "Spine2": "Chest", "Head": "Head", "Neck": "Neck"}
    for side in ("Left", "Right"):
        for source, target in [("UpLeg","Thigh"), ("Leg","Knee"), ("Foot","Foot"),
                               ("ToeBase","Toe"), ("Arm","Arm"), ("ForeArm","Elbow"), ("Hand","Wrist")]:
            aliases[side+source] = target+side[0]
    for bone in arm.data.bones:
        key = bone.name.removeprefix("mixamorig:")
        bone.name = aliases.get(key, key)
    assert all(key in body.vertex_groups for key in aliases.values())
    separate_feet(arm, body)

    # Rest the arms beside the torso for both the skeletal and distant bodies.
    # Apply the skin before rebinding so original vertex weights stay intact.
    for side, sign in [("L", 1), ("R", -1)]:
        bone = arm.pose.bones["Arm"+side]
        pose = bone.matrix.copy()
        bone.matrix = Matrix.Translation(pose.translation) @ Matrix.Rotation(
            radians(relax * sign), 4, "Y") @ pose.to_3x3().to_4x4()
    bpy.context.view_layer.update()
    bpy.context.view_layer.objects.active = body
    bpy.ops.object.modifier_apply(modifier=body.modifiers[0].name)
    bpy.context.view_layer.objects.active = arm
    bpy.ops.object.mode_set(mode="POSE")
    bpy.ops.pose.armature_apply()
    bpy.ops.object.mode_set(mode="OBJECT")

    scene.unit_settings.system = "METRIC"
    scene.unit_settings.scale_length = .01
    arm.scale *= height / body.dimensions.z
    bpy.ops.object.select_all(action="SELECT")
    bpy.ops.object.transform_apply(location=True, rotation=True, scale=True)
    bpy.context.view_layer.update()
    assert abs(body.dimensions.z - height) < .1, body.dimensions
    # Triangulate before tangent export (the originals include n-gons).
    bpy.context.view_layer.objects.active = body
    bpy.ops.object.modifier_apply(modifier=body.modifiers.new("Triangles","TRIANGULATE").name)
    body.modifiers.new("Skin","ARMATURE").object = arm
    body.data.materials.clear()
    body.data.materials.append(bpy.data.materials.new("M_"+name))
    image = bpy.data.images.load(str(jpg), check_existing=True)
    image.scale(2048, 2048)
    image.file_format = "PNG"
    image.filepath_raw = str(OUT / f"T_{name}.png")
    image.save()
    bpy.ops.export_scene.fbx(filepath=str(OUT / f"SK_{name}.fbx"), add_leaf_bones=False,
                             bake_anim=False, mesh_smooth_type="FACE", use_tspace=True)
    if name != "Player":
        export_proxy(body, OUT / (name+".json"), ratio=.15)


for entry in CAST:
    prepare(*entry)
