"""Write metre-scale authoring copies of the Canal rigs. Run in Blender background mode.

The animation tools measure in metres, while the game skeletons are in centimetres.
"""
from pathlib import Path
import bpy

ROOT = Path(__file__).resolve().parents[2] / "Saved"
for name in ("Player", "CitizenA", "CitizenB"):
    bpy.ops.wm.read_factory_settings(use_empty=True)
    bpy.ops.import_scene.fbx(filepath=str(ROOT / f"Canal/SK_{name}.fbx"))
    scene = bpy.context.scene
    # The importer keeps centimetre data under a 0.01 object scale. Applying it gives metres.
    scene.unit_settings.scale_length = 1
    (arm,) = (o for o in scene.objects if o.type == "ARMATURE")
    bpy.ops.object.select_all(action="SELECT")
    bpy.context.view_layer.objects.active = arm
    bpy.ops.object.transform_apply(location=True, rotation=True, scale=True)
    (body,) = (o for o in scene.objects if o.type == "MESH")
    print(name, tuple(body.dimensions), tuple(arm.scale), tuple(arm.rotation_euler))
    out = ROOT / f"CanalAnim/{name}"
    out.mkdir(parents=True, exist_ok=True)
    bpy.ops.wm.save_as_mainfile(filepath=str(out / f"{name}.blend"))
