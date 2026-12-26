"""Bake the Visual district with UE 5.9 -run=pythonscript. See docs/guides/victorian-city.md."""
from pathlib import Path
import sys
import unreal as u

sys.path.insert(0, str(Path(__file__).resolve().parent))
import victorian_geometry as geo
from victorian_lots import LOTS
from victorian_materials import make_materials, SUN_ELEVATION, SUN_AZIMUTH

ROOT = '/Game/PCSP/Victoria'
LEVEL = '/Game/PCSP/Maps/Map_PCSPDistrict_Portfolio_Visual'
assets = u.EditorAssetLibrary
actors = u.get_editor_subsystem(u.EditorActorSubsystem)



def save(asset):
    if not assets.save_loaded_asset(asset, False):
        raise RuntimeError('Save failed: '+asset.get_path_name())


def bake(name,m,mat,solid):
    path=ROOT+'/SM_'+name
    u.log(f'Victoria bake {name} {len(m.triangles)} triangles')
    b=u.GeometryScriptSimpleMeshBuffers(vertices=m.vertices,triangles=m.triangles,
                                        uv0=m.uv,vertex_colors=m.colors)
    dynamic=u.DynamicMesh()
    dynamic.append_buffers_to_mesh(b)
    if assets.does_asset_exist(path):
        mesh=assets.load_asset(path)
        opts=u.GeometryScriptCopyMeshToAssetOptions(enable_recompute_normals=True,enable_recompute_tangents=True)
        _,result=u.GeometryScript_AssetUtils.copy_mesh_to_static_mesh(dynamic,mesh,opts,u.GeometryScriptMeshWriteLOD())
    else:
        opts=u.GeometryScriptCreateNewStaticMeshAssetOptions(enable_recompute_normals=True,
                        enable_recompute_tangents=True,enable_collision=solid,enable_nanite=False)
        mesh,result=u.GeometryScript_NewAssetUtils.create_new_static_mesh_asset_from_mesh(dynamic,path,opts)
    if result!=u.GeometryScriptOutcomePins.SUCCESS:
        raise RuntimeError(path)
    mesh.set_material(0,mat)
    if solid:
        add_collision(mesh,name,[max(axis)-min(axis) for axis in zip(*m.vertices)])
    save(mesh)
    return mesh


def add_collision(mesh,name,bounds):
    w,d,h=bounds
    if name in ('Linden','Maple'):
        w,d,h=250,250,400
    elif name=='Rail':
        w,d,h=175,180,1260
    proxy=u.DynamicMesh()
    proxy.append_box(u.GeometryScriptPrimitiveOptions(),u.Transform(location=[0,0,h/2]),w,d,h,
                         origin=u.GeometryScriptPrimitiveOriginMode.CENTER)
    collision=u.GeometryScriptCollisionFromMeshOptions(method=u.GeometryScriptCollisionGenerationMethod.ALIGNED_BOXES)
    u.GeometryScript_Collision.set_static_mesh_collision_from_mesh(proxy,mesh,collision)


# name, frontage, depth, storeys, palette. Towers belong to named civic buildings.
HOUSES=[
    ('Rowan',1500,2540,4,0), ('Pearl',1500,2540,5,1), ('Iris',1500,2540,3,2),
    ('Arcade',3650,1550,4,3), ('Textile',3650,2010,5,4), ('Inn',1990,910,3,7),
    ('Tavern',2210,1660,4,5), ('Stacks',1610,2140,5,6), ('Market',4090,3290,4,2),
    ('Oriel',1750,2200,4,7), ('Court',2690,1970,5,0), ('Terrace',3350,2460,6,1)]
MONUMENTS=[
    ('Academy',6130,5970,5,5), ('Opera',4440,5480,5,0), ('Exchange',5160,4470,5,3),
    ('Clock',4680,4150,7,6), ('Station',4690,2940,4,4), ('Senate',4810,5540,6,1),
    ('Abbey',4670,6470,6,6), ('Conservatory',4150,5480,5,5), ('Museum',3390,4350,4,2)]


def make_kit(mat,trees,steam):
    kit={}
    pots={}
    for row in HOUSES+MONUMENTS:
        name,*args=row
        facade=geo.residence(*args,name if row in MONUMENTS else '')
        pots[name]=facade.pots[0]
        kit[name]=bake(name,facade,mat,True)
    for name,builder,solid in [('Lamp',geo.lamp,True),('Bench',geo.bench,True),
                                ('Linden',lambda:geo.tree(False),True),('Maple',lambda:geo.tree(True),True),
                                ('Rail',geo.viaduct,True),('Orrery',geo.orrery,False)]:
        kit[name]=bake(name,builder(),trees if name in ('Linden','Maple') else mat,solid)
    kit.update(bake_extras(mat))
    kit['Steam']=bake_steam(steam)
    return kit,pots


def bake_steam(steam):
    volume=geo.Mesh()
    volume.box(0,0,0,1000,1000,1500,geo.IVORY)
    return bake('Steam',volume,steam,False)


def bake_extras(mat):
    return {name:bake(name,builder(),mat,solid) for name,builder,solid in [
        ('Florist',geo.kiosk,True),('Cafe',geo.terrace,True),
        ('Bridge',geo.bridge_trim,False),('Banner',geo.standard,False),
        ('TeaCart',geo.tea_cart,True),('FestivalPost',geo.festival_post,True),
        ('Festoon',geo.festoon,False),('Aerostat',geo.aerostat,False),
        ('Horizon',geo.skyline,False),('Foothills',geo.foothills,False)]}


def promenade():
    # Keep booths on the apron outside the tram rails and clear of intersections.
    for x,y in [(22000,1260),(33600,1240),(36000,-1310),(39100,1280),
                (49430,1280),(54160,1230),(63100,1450),(67050,1450)]:
        yield 'TeaCart',x,y,-15,0 if y>0 else 180,1,'Street'
    for x in (23900,35200,41100,51800,55500,66200):
        for y in (-1370,1370):
            yield 'FestivalPost',x,y,-15,0,1,'Street'
        yield 'Festoon',x,0,-15,0,1,'Garlands'
    for x,y,z,s in [(73300,-5400,7200,.87),(84200,-4200,6500,.65),
                    (77000,4600,8350,1.18),(68600,18300,5700,.83),
                    (43900,37400,8600,1.16),(33000,43500,6500,.66)]:
        yield 'Aerostat',x,y,z,0,s,'Balloons'


def layout():
    yield from promenade()
    # Retain the playable right of way between the 118 existing interaction zones.
    for name,x,y in [
        ('Academy',22054,-7752),('Opera',36329,-11400),('Opera',36329,-5550),
        ('Stacks',21113,5516),('Market',24816,5362),('Exchange',34200,4501),
        ('Exchange',39800,4501),('Clock',65850,-8350),('Station',63300,5300),
        ('Station',68400,5300),('Senate',23150,17350),('Senate',23150,23150),
        ('Abbey',37050,20250),('Conservatory',63670,20250),
        ('Conservatory',68030,20250),('Museum',65850,33900)]:
        yield name,x,y,0,0,1,'Civic'
    for i,x in enumerate((49138,51938,54738)):
        for j,y in enumerate((-12373,-8373,-4373)):
            yield ('Rowan','Pearl','Iris')[(i+j)%3],x,y,0,0,1,'Homes'
    for name,x,y,sx,sy in [('Arcade',49798,3636,4300,3200),('Textile',49760,17467,4300,5600),
                           ('Inn',20943,32367,3800,3000),('Tavern',34924,32578,4800,3000),
                           ('Stacks',50163,32416,3800,3000)]:
        for i in range(4):
            yield name,x+i%2*sx,y+i//2*sy,0,180*(i%2),1,'Homes'
    # Street furniture and paired allées on the canal banks.
    for x in [20000,22500,25000]:
        yield 'Bench',x,2450,0,0,1,'Street'
    for x in (18750,27550,31450,42650,47550,56350,60250,71450):
        for y in ([13850,26650,30550,37250] if x<46000 else [-14750,-1950,1950,8650,13850,26650,30550,37250]):
            yield 'Lamp',x,y,0,0,1,'Street'
    for x in (19200,22500,25800,33000,36600,40100,42200):
        for y in (-1900,1770):
            yield 'Lamp',x,y,0,0,1,'Street'
    for x in (27600,31400):
        for y in (-13800,-10600,-7400,-4200,2800,5700,8300):
            yield 'Lamp',x,y,0,90,1,'Street'
    for x in (44600,47000):
        for y in (-14500,-10500,-6500,-2500,4000,8000,16000,20500,24500,32500,37500):
            yield 'Lamp',x,y,0,90,1,'Street'
    rng=geo.Random(172)
    for x in (17600,28700,43900,47020,57500,72500):
        for y in range(-15700,38900,1540):
            if x==47020 and any(abs(y-lamp)<380 for lamp in (-14500,-10500,-6500,-2500,4000,8000,16000,20500,24500,32500,37500)):
                continue
            if min(abs(y-k) for k in (0,11300,28600))>2050:
                yield rng.choice(('Linden','Linden','Maple')),x,y,-12,rng.randrange(360),rng.uniform(.76,1.19),'Garden'
    for y in (-950,10200,27800,38300):
        for x in range(19000,72500,1620):
            if min(abs(x-k) for k in (29500,45900,58300))>2300:
                yield rng.choice(('Linden','Maple')),x,y,-15,rng.randrange(360),rng.uniform(.7,1.08),'Garden'
    for i in range(-14,15):
        yield 'Rail',44700+i*2400,11900,-15,0,1,'Viaduct'
    # Extend the skyline beyond the play area without changing NavMesh coverage.
    for side in range(4):
        for row in range(3):
            for i in range(-7,8):
                offset=4650*i+row*770
                radius=31900+row*5350
                x,y=[(offset,radius),(radius,-offset),(-offset,-radius),(-radius,offset)][side]
                name=rng.choice(['Oriel','Terrace','Court','Rowan','Arcade','Tavern'])
                scale=rng.uniform(.87,1.19)
                yield name,45100+x,11200+y,0,-side*90,scale,'Vista'
    yield 'Orrery',45900,65600,0,0,1,'Vista'

    yield 'Foothills',45900,11200,0,0,1,'Backdrop'
    # Infill plots and trading stalls along the existing pavements.
    for name,x,y,angle,scale in LOTS:
        group='Market' if name in ('Cafe','Florist') else 'Infill'
        yield name,x,y,0,angle,scale,group
    for y in [0,11900,28600]:
        yield 'Bridge',45900,y,0,0,1,'Stonework'
    for x in (44600,47000):
        for y in (-14500,-10500,-6500,-2500,4000,8000,16000,20500,24500,32500,37500):
            yield 'Banner',x,y+204,0,0 if x<45900 else 180,1,'Standards'
    for side in range(4):
        for i in range(-3,4):
            offset=14000*i
            radius=rng.randint(48200,52600)
            x,y=[(offset,radius),(radius,-offset),(-offset,-radius),(-radius,offset)][side]
            yield 'Horizon',45100+x,11200+y,0,-side*90,rng.uniform(.94,1.12),'Skyline'


def lighting(by_label,atmosphere):
    nav=by_label['NavMeshBoundsVolume']
    nav.modify()
    nav.set_actor_location(u.Vector(860,11200,0),False,True)
    sun=by_label['DirectionalLight']
    sun.modify()
    sun.set_actor_rotation(u.Rotator(pitch=-SUN_ELEVATION,yaw=180+SUN_AZIMUTH,roll=0),False)
    light=sun.get_component_by_class(u.DirectionalLightComponent)
    light.set_editor_properties(dict(intensity=18.,light_color=u.Color(255,207,151,255),
                                     light_source_angle=2.15,contact_shadow_length=.024,
                                     volumetric_scattering_intensity=1.35,
                                     cast_cloud_shadows=True,cloud_shadow_strength=.27,
                                     cloud_shadow_extent=5.,cloud_shadow_map_resolution_scale=1.5,
                                     shadow_bias=.32,shadow_slope_bias=.38,shadow_sharpen=.18,
                                     enable_light_shaft_occlusion=True,
                                     dynamic_shadow_distance_movable_light=31000,
                                     dynamic_shadow_cascades=4))
    sky=by_label['SkyLight']
    sky.modify()
    sky.get_component_by_class(u.SkyLightComponent).set_editor_properties(
        dict(intensity=1.18,lower_hemisphere_is_black=True,
             lower_hemisphere_color=u.LinearColor(.17,.113,.106,1)))
    cloud=by_label['VolumetricCloud']
    cloud.modify()
    cloud.get_component_by_class(u.VolumetricCloudComponent).set_editor_properties(
        dict(layer_bottom_altitude=1.7,layer_height=6.2))
    fog=by_label['ExponentialHeightFog']
    fog.modify()
    fog.set_actor_location(u.Vector(45000,11000,1000),False,True)
    fog.get_component_by_class(u.ExponentialHeightFogComponent).set_editor_properties(
        dict(fog_density=.038,fog_height_falloff=.24,start_distance=900,
             enable_volumetric_fog=True,volumetric_fog_distance=19000.,
             volumetric_fog_extinction_scale=.72,volumetric_fog_scattering_distribution=.68,
             fog_inscattering_luminance=u.LinearColor(.66,.48,.55,1)))
    post=by_label['PostProcessVolume']
    post.modify()
    settings=post.get_editor_property('settings')
    for key,value in dict(auto_exposure_min_brightness=.78,auto_exposure_max_brightness=.78,
                          auto_exposure_bias=.08,bloom_intensity=.82,ambient_occlusion_intensity=1.,
                          ambient_occlusion_radius=145.,ambient_occlusion_power=1.8,
                          screen_space_reflection_quality=80.,screen_space_reflection_intensity=95.,
                          screen_space_reflection_max_roughness=.57,vignette_intensity=.29,
                          color_saturation=u.Vector4(1,1,1,1.04),
                          color_contrast=u.Vector4(1,1,1,1.085),
                          motion_blur_amount=0.).items():
        settings.set_editor_property('override_'+key,True)
        settings.set_editor_property(key,value)
    blends=settings.weighted_blendables
    effects=[effect for effect in blends.array if effect.get_editor_property('object')!=atmosphere]
    new=u.WeightedBlendable()
    new.set_editor_property('weight',1.)
    new.set_editor_property('object',atmosphere)
    blends.set_editor_property('array',effects+[new])
    settings.set_editor_property('weighted_blendables',blends)
    post.set_editor_property('settings',settings)
    start=by_label['PlayerStart']
    start.modify()
    start.set_actor_location_and_rotation(u.Vector(54100,-14500,3690),u.Rotator(pitch=-10,yaw=104,roll=0),False,True)


def placements(pots):
    for name,x,y,z,yaw,scale,group in layout():
        height=1.
        if group in ('Civic','Homes','Infill') or (group=='Vista' and name!='Orrery'):
            height=geo.Random(x*31+y).uniform(.88,1.31)
        elif group=='Skyline':
            height=geo.Random(x*31+y).uniform(.74,1.24)
        yield name,x,y,z,yaw,scale,group,height
        if group in ('Homes','Infill','Civic') and geo.Random(x+y*11).random()<.39:
            dx,dy,dz=pots[name]
            angle=yaw*geo.pi/180.
            px=round(x+scale*(dx*geo.cos(angle)-dy*geo.sin(angle)))
            py=round(y+scale*(dy*geo.cos(angle)+dx*geo.sin(angle)))
            yield 'Steam',px,py,z+dz*scale*height,0,1,'Steam',1


def place_actor(existing,kit,label,name,x,y,z,yaw,scale,group,height):
    loc,rot=u.Vector(x,y,z),u.Rotator(yaw=yaw)
    a=existing.get(label)
    if not a:
        a=actors.spawn_actor_from_class(u.StaticMeshActor,loc,rot)
        a.set_actor_label(label)
        a.set_folder_path('PCSP_City/Victoria/'+group)
    a.modify()
    a.set_editor_property('is_spatially_loaded',False)
    a.set_actor_location_and_rotation(loc,rot,False,True)
    a.set_actor_scale3d(u.Vector(scale,scale,scale*height))
    comp=a.static_mesh_component
    comp.set_static_mesh(kit[name])
    solid=group not in ('Vista','Skyline','Backdrop','Stonework','Standards','Steam','Garlands','Balloons')
    comp.set_collision_profile_name('BlockAll' if solid else 'NoCollision')
    comp.set_editor_property('cast_shadow',group not in ('Vista','Skyline','Backdrop','Steam','Balloons'))
    a.set_editor_property('tags',['PCSP.City.Obstacle'] if group in ('Civic','Homes','Street','Infill','Market') else [])


def populate(mats,kit,pots):
    if not u.get_editor_subsystem(u.LevelEditorSubsystem).load_level(LEVEL):
        raise RuntimeError(LEVEL)
    existing={a.get_actor_label():a for a in actors.get_all_level_actors()}
    zones=[a for a in existing.values() if a.get_class().get_name()=='BP_AffordanceZone_C']
    assert len(zones)==118 and sum(len(a.get_editor_property('interaction_slots')) for a in zones)==1704
    # Keep the research markers available in the editor. Hide them in Play.
    for zone in zones:
        markers=zone.get_editor_property('slot_markers')
        zone.modify()
        markers.modify()
        markers.set_hidden_in_game(True)
    lighting(existing,mats['Air'])
    obsolete=[]
    surfaces=0
    for label,a in existing.items():
        folder=str(a.get_folder_path())
        if not folder.startswith('PCSP_City/'):
            continue
        kind=a.get_class().get_name()
        if kind.startswith('KB3D_DPK_') or (kind=='PCGVolume' and label.startswith('City_PCG_')):
            obsolete.append(a)
        elif kind=='StaticMeshActor' and label.startswith('City_'):
            key=('Water' if label=='City_Canal_Water' else
                 'Road' if label.startswith(('City_Roadbed','City_Bridge_Deck','City_Canal_Bottom')) else
                 'Court' if label.startswith('City_Court_') else
                 'Trim' if any(k in label for k in ('Parapet','Curb','Pier')) else 'Walk')
            a.modify()
            a.set_editor_property('tags',[t for t in a.get_editor_property('tags') if 'Dieselpunk' not in str(t)])
            a.static_mesh_component.set_editor_property('override_materials',[mats[key]])
            surfaces+=1
    assert surfaces==144, surfaces
    u.log(f'Victoria: replacing {len(obsolete)} legacy actors, {surfaces} surfaces')
    wanted=set()
    for name,x,y,z,yaw,scale,group,height in placements(pots):
        label=f'Victoria_{group}_{x}_{y}'
        assert label not in wanted,label
        wanted.add(label)
        place_actor(existing,kit,label,name,x,y,z,yaw,scale,group,height)
    for label,a in existing.items():
        if str(a.get_folder_path()).startswith('PCSP_City/Victoria/') and label not in wanted:
            obsolete.append(a)
    # A commandlet can leave deleted external actor packages on disk.
    # Emit a list for review whenever the footprint of the kit changes.
    retired=[a.get_package().get_path_name() for a in obsolete]
    if obsolete and not actors.destroy_actors(obsolete):
        raise RuntimeError('Could not retire legacy actors')
    if not u.EditorLoadingAndSavingUtils.save_dirty_packages(True,True):
        raise RuntimeError('Saving Visual failed')
    if retired:
        Path(u.Paths.project_saved_dir(),'victoria-retired.txt').write_text('\n'.join(retired))
    u.log(f'Victoria saved {len(wanted)} actors, {len(zones)} zones')


if __name__=='__main__':
    materials=make_materials()
    populate(materials,*make_kit(materials['House'],materials['Tree'],materials['Steam']))
