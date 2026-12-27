"""Render the exported assets in a neutral studio, independently of UE."""
from pathlib import Path
import bpy
from mathutils import Vector

out=Path(__file__).resolve().parents[1]/'Saved/Canal'
bpy.ops.object.select_all(action='SELECT')
bpy.ops.object.delete(use_global=False)
scene=bpy.context.scene
scene.unit_settings.scale_length=.01
for i,name in enumerate(('CitizenA','Player','CitizenB')):
    bpy.ops.import_scene.fbx(filepath=str(out/('SK_'+name+'.fbx')))
    for obj in bpy.context.selected_objects:
        if obj.type=='ARMATURE':
            obj.location.x=(i-1)*78
        if obj.type=='MESH':
            obj.active_material.use_nodes=True
            nodes=obj.active_material.node_tree.nodes
            bsdf=nodes.get('Principled BSDF')
            for link in list(bsdf.inputs['Alpha'].links):
                obj.active_material.node_tree.links.remove(link)
            bsdf.inputs['Alpha'].default_value=1.
            tex=nodes.new('ShaderNodeTexImage')
            tex.image=bpy.data.images.load(str(out/('T_'+name+'.png')))
            tex.image.alpha_mode='CHANNEL_PACKED'
            obj.active_material.node_tree.links.new(tex.outputs[0],nodes.get('Principled BSDF').inputs['Base Color'])
            print(name,obj.dimensions)
scene.render.engine='CYCLES'
scene.cycles.samples=5
scene.cycles.use_denoising=True
scene.world.color=(.24,.29,.39)
def aim(obj,z):
    obj.rotation_euler=(Vector((0,0,z))-obj.location).to_track_quat('-Z','Y').to_euler()
for pos,power,size,color in [((-160,-280,300),2400000,190,(1,.86,.77)),((140,90,250),3600000,170,(.62,.77,1)),((80,-250,130),850000,200,(1,1,1))]:
    bpy.ops.object.light_add(type='AREA',location=pos)
    light=bpy.context.object
    light.data.energy=power
    light.data.size=size
    light.data.color=color
    aim(light,110)
bpy.ops.object.camera_add(location=(0,-620,103))
scene.camera=bpy.context.object
scene.camera.data.type='ORTHO'
scene.camera.data.ortho_scale=335
aim(scene.camera,87)
scene.render.resolution_x=1440
scene.render.resolution_y=860
scene.render.filepath=str(out/'Lineup.png')
bpy.ops.render.render(write_still=True)
