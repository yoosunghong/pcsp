"""Import Blender's four rigs and the textile atlases, then rebuild only the atmosphere."""
from pathlib import Path
import json
import sys
import unreal as u

sys.path.insert(0, str(Path(__file__).resolve().parent))
import victorian_materials as vm

root='/Game/PCSP/Canal'
src=Path(u.Paths.convert_relative_path_to_full(u.Paths.project_saved_dir()))/'Canal'
assets=u.EditorAssetLibrary
tools=u.AssetToolsHelpers.get_asset_tools()
edit=u.MaterialEditingLibrary


def save(asset):
    if not assets.save_loaded_asset(asset,False):
        raise RuntimeError(asset.get_path_name())


def import_file(filename, options=None):
    path=src/filename
    assert path.exists(),path
    job=u.AssetImportTask()
    job.set_editor_properties(dict(automated=True,filename=str(path),destination_path=root,
                                   replace_existing=True,save=True))
    if options:
        job.set_editor_property('options',options)
    tools.import_asset_tasks([job])
    u.log(str(job.get_editor_property('imported_object_paths')))
    obj=assets.load_asset(root+'/'+path.stem)
    if not obj:
        raise RuntimeError(filename)
    return obj


def costume(name,tex,crowd=False):
    key='M_'+name
    mat=(assets.load_asset(root+'/'+key) if assets.does_asset_exist(root+'/'+key)
         else tools.create_asset(key,root,u.Material,u.MaterialFactoryNew()))
    edit.delete_all_material_expressions(mat)
    mat.set_editor_properties(dict(two_sided=True,used_with_skeletal_mesh=not crowd,
                                    used_with_instanced_static_meshes=crowd))
    sample=edit.create_material_expression(mat,u.MaterialExpressionTextureSample,-800,0)
    sample.set_editor_property('texture',tex)
    assert edit.connect_material_property(sample,'RGB',u.MaterialProperty.MP_BASE_COLOR)
    # Soft studio fill keeps the silhouette, brass and textile colours readable at dusk.
    fill=edit.create_material_expression(mat,u.MaterialExpressionMultiply,-460,-340)
    fill.set_editor_property('const_b',.14 if crowd else .24)
    assert edit.connect_material_expressions(sample,'RGB',fill,'A')
    assert edit.connect_material_property(fill,'',u.MaterialProperty.MP_EMISSIVE_COLOR)
    if crowd:
        sway=edit.create_material_expression(mat,u.MaterialExpressionCustom,-330,670)
        sources={'Weights':edit.create_material_expression(mat,u.MaterialExpressionVertexColor,-880,600)}
        for i,keyname in enumerate(['DX','DY','Lift','Bob']):
            node=edit.create_material_expression(mat,u.MaterialExpressionPerInstanceCustomData,-880,790+i*120)
            node.set_editor_property('data_index',i)
            sources[keyname]=node
        pins=[]
        for keyname in sources:
            pin=u.CustomInput()
            pin.set_editor_property('input_name',keyname)
            pins.append(pin)
        sway.set_editor_properties(dict(inputs=pins,code="""
float swing=Weights.r-Weights.g;
return float3(float2(DX,DY)*swing, Bob+max(0.,Lift*sign(swing))*Weights.b);
""",output_type=u.CustomMaterialOutputType.CMOT_FLOAT3))
        for keyname,node in sources.items():
            assert edit.connect_material_expressions(node,'',sway,keyname)
        assert edit.connect_material_property(sway,'',u.MaterialProperty.MP_WORLD_POSITION_OFFSET)
    for y,prop,code in [(100,u.MaterialProperty.MP_ROUGHNESS,'return .85-.65*Mask;'),
                        (300,u.MaterialProperty.MP_METALLIC,'return smoothstep(.83,.94,Mask);')]:
        shader=edit.create_material_expression(mat,u.MaterialExpressionCustom,-330,y)
        pin=u.CustomInput()
        pin.set_editor_property('input_name','Mask')
        shader.set_editor_properties(dict(inputs=[pin],code=code,output_type=u.CustomMaterialOutputType.CMOT_FLOAT1))
        assert edit.connect_material_expressions(sample,'A',shader,'Mask')
        assert edit.connect_material_property(shader,'',prop)
    edit.layout_material_expressions(mat)
    save(mat)
    return mat


def proxy(name,tex):
    vertices,triangles,uv,weights=json.loads((src/(name+'.json')).read_text())
    # The FBX importer inverts V. Geometry Script takes Unreal UVs directly.
    data=u.GeometryScriptSimpleMeshBuffers(vertices=vertices,triangles=[t[::-1] for t in triangles],
                                           uv0=[(x,1-y) for x,y in uv],vertex_colors=weights)
    dynamic=u.DynamicMesh()
    dynamic.append_buffers_to_mesh(data)
    path=root+'/SM_'+name
    if assets.does_asset_exist(path):
        mesh=assets.load_asset(path)
        opts=u.GeometryScriptCopyMeshToAssetOptions(enable_recompute_normals=True,enable_recompute_tangents=True)
        _,result=u.GeometryScript_AssetUtils.copy_mesh_to_static_mesh(dynamic,mesh,opts,u.GeometryScriptMeshWriteLOD())
    else:
        opts=u.GeometryScriptCreateNewStaticMeshAssetOptions(enable_recompute_normals=True,
                        enable_recompute_tangents=True,enable_collision=False,enable_nanite=False)
        mesh,result=u.GeometryScript_NewAssetUtils.create_new_static_mesh_asset_from_mesh(dynamic,path,opts)
    assert result==u.GeometryScriptOutcomePins.SUCCESS
    mesh.set_material(0,costume('Crowd_'+name,tex,True))
    save(mesh)


def bake():
    if not assets.does_asset_exist(root+'/MPC_Canal'):
        lighting=tools.create_asset('MPC_Canal',root,u.MaterialParameterCollection,u.MaterialParameterCollectionFactoryNew())
        params=[]
        for key in ['Snow','Sunset','Night']:
            param=u.CollectionScalarParameter()
            param.set_editor_properties(dict(parameter_name=key,default_value=0.))
            params.append(param)
        lighting.set_editor_property('scalar_parameters',params)
        save(lighting)
    vm.material('M_VictoriaAtmosphere',vm.weather_collection(),glow=vm.AIR,kind='air')
    for name in ('Lyra','Iris','Bram','Celia'):
        tex=import_file('T_'+name+'.png')
        mat=costume(name,tex)
        if name!='Lyra':
            proxy(name,tex)
        opts=u.FbxImportUI()
        opts.set_editor_properties(dict(automated_import_should_detect_type=False,
            mesh_type_to_import=u.FBXImportType.FBXIT_SKELETAL_MESH,import_as_skeletal=True,
            import_mesh=True,import_textures=False,import_materials=False,import_animations=False,
            create_physics_asset=False))
        mesh=import_file('SK_'+name+'.fbx',opts)
        assert isinstance(mesh,u.SkeletalMesh)
        # Array iteration returns value copies. Write a fresh array back to the mesh.
        slots=list(mesh.get_editor_property('materials'))
        u.log('Canal import slots '+str(slots))
        if not slots:
            slots=[u.SkeletalMaterial()]
        for slot in slots:
            slot.set_editor_property('material_interface',mat)
        mesh.modify()
        mesh.set_editor_property('materials',slots)
        assigned=mesh.get_editor_property('materials')[0].get_editor_property('material_interface')
        assert assigned==mat,(assigned,mat)
        save(mesh)
        u.log('Canal bake '+name+' '+str(mesh.get_bounds()))
    u.log('Canal bake complete')


bake()
