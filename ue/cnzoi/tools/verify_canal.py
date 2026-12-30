"""Load saved packages in a fresh UE commandlet, including texture binds and controls."""
from pathlib import Path
import sys
import unreal as u
sys.path.insert(0,str(Path(__file__).resolve().parent))
from generate_canal_audio import CUES,LOOPS

root='/Game/PCSP/Canal/'
lib=u.EditorAssetLibrary
for name in ['Player','CitizenA','CitizenB']:
    mesh=lib.load_asset(root+'SK_'+name)
    tex=lib.load_asset(root+'T_'+name)
    mat=lib.load_asset(root+'M_'+name)
    assert isinstance(mesh,u.SkeletalMesh) and mesh.get_editor_property('skeleton')
    assert isinstance(tex,u.Texture2D)
    assert isinstance(mat,u.Material)
    assert tex.blueprint_get_size_x()==tex.blueprint_get_size_y()==2048
    slots=mesh.get_editor_property('materials')
    assert len(slots)==1 and slots[0].get_editor_property('material_interface')==mat,(name,str(slots))
    if name!='Player':
        proxy=lib.load_asset(root+'SM_'+name)
        assert isinstance(proxy,u.StaticMesh) and 1000 < proxy.get_num_triangles(0) < 3000
        assert proxy.get_material(0)==lib.load_asset(root+'M_Crowd_'+name)
    for clip,length in dict(Idle=2,Walk=.8,Run=.5,**(dict(JumpStart=.2,JumpAir=.7,Land=.4) if name=='Player' else {})).items():
        sequence=lib.load_asset(root+'Anim/A_%s_%s'%(name,clip))
        assert isinstance(sequence,u.AnimSequence) and sequence.get_editor_property('skeleton')==mesh.get_editor_property('skeleton'),clip
        assert length < sequence.get_play_length() < length*2,(name,clip,sequence.get_play_length())
        assert u.AnimationLibrary.does_curve_exist(sequence,'Stride',u.RawCurveTrackTypes.RCT_FLOAT),clip
    bounds=mesh.get_bounds()
    height=bounds.box_extent.z*2
    assert 160<height<200,(name,height)
    u.log('Canal verified '+name+' height '+str(height))
for cue in CUES:
    sound=lib.load_asset(root+'Audio/SW_'+cue)
    assert isinstance(sound,u.SoundWave), cue
    assert sound.get_editor_property('looping') == (cue in LOOPS), cue
u.log('Canal verified %d sound waves and %d loops'%(len(CUES),len(LOOPS)))
sky=lib.load_asset(root+'MPC_Canal')
keys={str(p.get_editor_property('parameter_name')) for p in sky.get_editor_property('scalar_parameters')}
assert keys=={'Snow','Night','Sunset','Morning'}, keys
assert 'ToSun' in {str(p.get_editor_property('parameter_name')) for p in sky.get_editor_property('vector_parameters')}
field=lib.load_asset('/Game/PCSP/Victoria/SM_Precipitation')
assert isinstance(field,u.StaticMesh) and field.get_num_triangles(0)==54600
assert field.get_material(0)==lib.load_asset('/Game/PCSP/Victoria/M_Precipitation')
assert lib.load_asset('/Game/PCSP/Victoria/M_VictoriaAtmosphere')
u.log('Canal verification PASS')
