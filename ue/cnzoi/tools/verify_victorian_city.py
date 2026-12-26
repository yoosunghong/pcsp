"""UE editor commandlet validation. Load saved external actors in a fresh process."""
from collections import Counter
from pathlib import Path
import json
import unreal as u

level='/Game/PCSP/Maps/Map_PCSPDistrict_Portfolio_Visual'
assert u.get_editor_subsystem(u.LevelEditorSubsystem).load_level(level)
actors=u.get_editor_subsystem(u.EditorActorSubsystem).get_all_level_actors()
counts=Counter()
slots=[]
obstacles=[]
for a in actors:
    label=a.get_actor_label()
    kind=a.get_class().get_name()
    assert not kind.startswith('KB3D_DPK_') and not label.startswith('City_PCG_'), label
    if label=='DirectionalLight':
        rot=a.get_actor_rotation()
        light=a.get_component_by_class(u.DirectionalLightComponent)
        assert abs(rot.pitch+9.5)<.01 and abs(rot.yaw-177)<.01,rot
        assert light.get_editor_property('atmosphere_sun_light')
        counts['sun']+=1
    if label=='PostProcessVolume':
        effects=a.get_editor_property('settings').weighted_blendables.array
        counts['atmosphere']+=sum(e.get_editor_property('weight')>0 and
            e.get_editor_property('object')==u.load_asset('/Game/PCSP/Victoria/M_VictoriaAtmosphere')
            for e in effects)
    if kind=='NavMeshBoundsVolume':
        c,e=a.get_actor_bounds(False)
        assert c.y-e.y<=-17400 and c.y+e.y>=39800
        counts['nav_bounds']+=1
    if kind=='BP_AffordanceZone_C':
        counts['zones']+=1
        assert a.get_editor_property('slot_markers').get_editor_property('hidden_in_game'),label
        for slot in a.get_editor_property('interaction_slots'):
            pos=a.get_actor_transform().transform_location(slot.get_editor_property('relative_location'))
            slots.append((label,pos.x,pos.y))
    if kind!='StaticMeshActor' or not label.startswith(('Victoria_','City_')):
        continue
    comp=a.static_mesh_component
    assert comp.get_material(0).get_path_name().startswith('/Game/PCSP/Victoria/'), label
    if label.startswith('Victoria_'):
        assert comp.static_mesh.get_path_name().startswith('/Game/PCSP/Victoria/'), label
        assert not a.get_editor_property('is_spatially_loaded'),label
        group=label.split('_')[1]
        counts[group]+=1
        if group in ('Infill','Market','Street'):
            assert 'PCSP.City.Obstacle' in map(str,a.get_editor_property('tags')),label
        if group in ('Garlands','Balloons'):
            assert 'PCSP.City.Obstacle' not in map(str,a.get_editor_property('tags')),label
            assert str(comp.get_collision_profile_name())=='NoCollision',label
            assert comp.static_mesh.get_name()==('SM_Festoon' if group=='Garlands' else 'SM_Aerostat')
        if group=='Street' and comp.static_mesh.get_name() in ('SM_TeaCart','SM_FestivalPost'):
            counts[comp.static_mesh.get_name()]+=1
            assert str(comp.get_collision_profile_name())=='BlockAll',label
        if group=='Steam':
            assert comp.get_material(0).get_name()=='M_Steam',label
        if group=='Garden':
            assert comp.get_material(0).get_name()=='M_Linden',label
    else:
        counts['surfaces']+=1
        if label=='City_Canal_Water':
            assert comp.get_material(0).get_name()=='M_Canal'
            counts['canal']+=1
    if label.startswith(('Victoria_Garden_', 'Victoria_Viaduct_')):
        # Only trunks and pier feet collide. Their full render bounds span sidewalks.
        x,y,_=a.get_actor_location().to_tuple()
        radius=(125*a.get_actor_scale3d().x if 'Garden' in label else 90)
        obstacles.append((label,x,y,radius,radius))
    if 'PCSP.City.Obstacle' in map(str,a.get_editor_property('tags')):
        c,e=a.get_actor_bounds(True)
        assert e.x>0 and e.y>0,label
        obstacles.append((label,c.x,c.y,e.x,e.y))
counts.update(slots=len(slots),obstacles=len(obstacles))
blocked=[(zone,x,y,label) for zone,x,y in slots for label,cx,cy,ex,ey in obstacles
         if max(abs(x-cx)-ex,0)**2+max(abs(y-cy)-ey,0)**2<105**2]
report=dict(counts=counts,blocked=blocked)
u.log('Victoria audit '+json.dumps(report)[:1200])
Path(u.Paths.project_saved_dir(),'victoria-audit.json').write_text(json.dumps(report,indent=2))
assert counts['zones']==118 and len(slots)==1704
assert counts['Civic']==16 and counts['Homes']==29 and counts['surfaces']==144
assert counts['nav_bounds']==counts['atmosphere']==counts['canal']==1
assert counts['Infill']==29 and counts['Market']==53
assert counts['Steam']==36 and counts['Backdrop']==1
assert counts['Stonework']==3 and counts['Standards']==22 and counts['Skyline']==28
assert counts['Garden']==268 and counts['Viaduct']==29 and counts['Vista']==181
assert counts['sun']==1 and counts['Garlands']==counts['Balloons']==6
assert counts['SM_FestivalPost']==12 and counts['SM_TeaCart']==8
assert not blocked,blocked[:3]
