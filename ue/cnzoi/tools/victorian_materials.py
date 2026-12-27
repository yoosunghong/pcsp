"""Victoria's shared weather, hand-painted surface treatments and depth contours."""
from math import cos, radians, sin
import unreal as u

ROOT = '/Game/PCSP/Victoria'
edit = u.MaterialEditingLibrary
lib = u.EditorAssetLibrary
tools = u.AssetToolsHelpers.get_asset_tools()
mp = u.MaterialProperty

# World direction towards the disc, also used by the saved directional light.
SUN_ELEVATION, SUN_AZIMUTH = 9.5, -3.
elevation, azimuth = map(radians, (SUN_ELEVATION, SUN_AZIMUTH))
SUN = u.LinearColor(cos(azimuth)*cos(elevation),sin(azimuth)*cos(elevation),sin(elevation),1.)

# Material collection override -1 runs a passing shower, 0..1 fixes rain intensity.
WEATHER = """
float storm = smoothstep(.60,.94,-cos(T*.02618));
float rain = saturate(Weather < 0 ? storm : Weather);
float wet = saturate(Weather < 0 ? max(storm,smoothstep(.18,.98,-cos(T*.02618-.53))) : Weather);
"""
NOISE = """
struct PaintNoise {
    float hash(float2 p) {
        float3 h=frac(p.xyx*float3(.1031,.103,.0973));
        h += dot(h,h.yzx+33.33);
        return frac((h.x+h.y)*h.z);
    }
    float noise(float2 p) {
        float2 f=frac(p), i=floor(p);
        f=f*f*(3.-2.*f);
        return lerp(lerp(hash(i),hash(i+float2(1,0)),f.x),
                    lerp(hash(i+float2(0,1)),hash(i+1.),f.x),f.y);
    }
    float fbm(float2 p) {
        float n=.55*noise(p);
        p=mul(float2x2(1.6,1.27,-1.27,1.6),p);
        n+=.27*noise(p);
        return n+.13*noise(p*2.13)+.05*noise(p*4.87);
    }
} brush;
"""
BASIS = """
float3 ng=normalize(Parameters.TangentToWorld[2]);
float2 st=abs(ng.z)>.74 ? P.xy : float2(abs(ng.x)>.7 ? P.y:P.x,P.z);
"""
RELIEF = """
// Surface gradient from the height field. Works on sloping and vertical faces.
float3 dx=ddx(P), dy=ddy(P);
float3 s=cross(dy,ng), t=cross(ng,dx);
float det=dot(dx,s);
float3 gradient=(ddx(height)*s+ddy(height)*t)*sign(det)/max(abs(det),.0001);
return normalize(ng-gradient*min(1.,.52/max(.01,length(gradient))));
"""
JOINTS = """
float2 q=st/tile;
float2 fw=max(fwidth(q),.0001);
float detail=saturate(1.-max(fw.x,fw.y)*.95);
q.x+=.5*fmod(abs(floor(q.y)),2.);
float id=brush.hash(floor(q));
float2 edge=(.5-abs(frac(q)-.5))*tile;
float seam=min(edge.x,edge.y);
float grain=brush.noise(st*.23);
float patina=brush.fbm(st*.0056);
float joint=(1.-smoothstep(.38,1.66,seam+.4*grain))*detail;
float block=.91+.18*(id-.5)*detail+.26*(patina-.5)+.14*(grain-.5)*detail;
"""
STONE = """
float type=round(Finish*10.);
float2 tile=type==2 ? float2(35,22) : float2(79,37);
""" + JOINTS
FACADE=WEATHER+NOISE+BASIS+STONE+"""
float3 c=Paint.rgb;
float3 sun=normalize(ToSun.rgb);
float diffuse=dot(N,sun);
float rim=pow(1.-saturate(dot(N,V)),4.);
float3 band=lerp(float3(.79,.87,1.06),float3(1.09,1.02,.92),smoothstep(.07,.18,diffuse));
float fadeDist=saturate(1.-length(ddx(P))*.035);
if(type==1 || type==2) {
    float layer=frac(q.y);
    float occlusion=1.-joint*.49;
    float3 mineral=lerp(float3(.74,.72,.68),float3(1.13,1.10,1.12),patina);
    c*=block*occlusion*mineral;
    if(type==2) {
        c*=lerp(.82,1.12,lerp(.5,layer,detail))*(.91+.17*id);
        c*=lerp(1.,.54,smoothstep(.67,.87,patina));
        c*=1.-.23*wet;
    } else {
        float floorBand=frac((P.z-468.)/395.);
        c*=.67+.33*smoothstep(0.,.19,min(floorBand,1.-floorBand));
        float streaks=brush.noise(st*float2(.067,.003));
        c*=.73+.27*smoothstep(20.,412.,P.z+streaks*113.);
        c*=1.-.27*streaks*streaks;
    }
} else if(type==3 || (type==4 && Paint.g<.43)) {
    // Window recess, curtain folds, reflected skyline and diagonal catchlights.
    float2 uv=Tex.xy;
    float2 pane=uv+.095*float2(dot(V,float3(-ng.y,ng.x,0)),V.z);
    float3 ray=reflect(-V,N);
    float ledge=saturate(min(min(uv.x,1.-uv.x),min(uv.y,1.-uv.y))*9.);
    float folds=sin(pane.x*55.)*.08+.8;
    float curtain=smoothstep(.32,.44,abs(pane.x-.5)+.094*(1.-pane.y));
    float3 room=lerp(c*.28,c*float3(1.4,1.12,.79)*folds,curtain);
    float horizon=ray.z+.32*patina-.29-.15*brush.noise(float2(st.x*.004+ray.x*4.,1.));
    float3 reflection=lerp(float3(.044,.079,.112),float3(.44,.63,.8),smoothstep(-.04,.04,horizon));
    float glint=1.-smoothstep(.02,.072,abs(frac(st.x*.002+st.y*.0024+ray.x*.34)-.52));
    c=lerp(room,reflection,.21+.52*rim)+.075*glint;
    c*=lerp(.46,1.,ledge);
} else if(type==7) {
    float weave=sin(st.x*3.1)*sin(st.y*3.6)*.05*fadeDist;
    c*=.97+.16*patina+weave;
} else if(type==8) {
    float grainLine=brush.noise(float2(st.x*.032,st.y*.83+patina*12.));
    c*=.67+.58*grainLine+.19*patina;
} else {
    c*=.83+.24*patina+.075*grain*fadeDist;
}
float cover=Snow*smoothstep(.32,.83,ng.z)*smoothstep(.16,.59,patina+.19*grain);
float3 frost=float3(.71,.775,.835)*(.87+.19*patina+.105*grain-.09*joint);
return lerp(c*lerp(band,1.,.81*Snow+.56*rain)*(1.-rain*.14),frost,cover);
"""
FACADE_NORMAL=NOISE+BASIS+STONE+"""
float height=(type==1 ? .73 : .04)*(1.-joint)+grain*.09;
if(type==2) height=1.18*frac(q.y)-joint*.38+grain*.066;
if(type==3 || type==4) height=.11*patina;
height*=detail*(1.-.72*Snow*smoothstep(.32,.83,ng.z));
""" + RELIEF
EMISSION=WEATHER+"""
float type=round(Finish*10.);
float rim=pow(1.-saturate(dot(N,V)),4.);
if(type==4) {
    float curtain=lerp(.58,1.1,smoothstep(.0,.34,Tex.x*(1.-Tex.x)*1.33));
    float window=(.75+.76*rain+1.52*Night+.53*Sunset+.51*Snow)*curtain*(.88+.12*sin(Tex.x*54.));
    return Paint.rgb*(Paint.b>.78?18.:(Paint.g>.51?4.6:window));
}
float3 frost=float3(.034,.05,.067)*Snow*Night*smoothstep(.32,.84,N.z);
return frost+Paint.rgb*(.059+.12*rim)*(1.-Night*.47)+(type==3 ? float3(.022,.048,.088)*(.20+rim) : 0.);
"""
ROUGH=WEATHER+"""
float type=round(Finish*10.);
float rough=type==3 ? .135 : type==6 ? .24 : type==8 ? .36 : type==2 ? .59-.34*wet : .79-.12*wet;
return lerp(rough,.84,Snow*smoothstep(.32,.83,Parameters.TangentToWorld[2].z));
"""
PAVING=WEATHER+NOISE+BASIS+"""
float2 tile=float2(TILES);
""" + JOINTS + """
// Residual water in depressions. Keep raised cobbles and vertical kerbs dry.
float footprint=brush.fbm(st*float2(.0031,.0054)+12.);
float basin=footprint+.12*(patina-.5)+.042*(grain-.5)-.062*(id-.5)*detail;
float pool=smoothstep(.594,.643,basin+.18*wet)*saturate(ng.z);
float polish=saturate(.27+footprint*.51+wet*.27-.36*(id-.5)*detail);
// Wind-scoured patches, compressed snow in tram lanes and exposed steel.
float drift=brush.fbm(st*float2(.0031,.0083)+patina*.61);
float powder=.61*drift+.29*patina+.10*grain-.065*joint;
float lane=0.;
float steel=0.;
TRACK_MASK
float deposit=Snow*smoothstep(.4,.86,ng.z);
float blanket=deposit*smoothstep(.23,.47,powder-.22*lane)*(1.-steel);
float slush=saturate(deposit-blanket)*(1.-steel);
pool=max(pool,slush*(.45+.48*footprint));
"""
TRACK_MASK="""
float trackDist=min(abs(P.y),min(abs(P.y-11900.),abs(P.y-28600.)));
float toRail=abs(abs(trackDist-267.)-76.);
lane=1.-smoothstep(8.,64.+45.*patina,toRail);
steel=1.-smoothstep(4.,7.+fwidth(trackDist),toRail);
"""
SNOW_PAVING="""
float3 ice=lerp(float3(.46,.481,.493),float3(.78,.822,.857),smoothstep(.21,.6,powder));
ice*=.905+.16*drift+.068*grain-.048*joint;
return lerp(c*(1.-.32*slush),ice,blanket);
"""
PAVE_COLOR="""
float hue=(brush.hash(floor(q)+7.)-.5)*detail;
float3 c=float3(TINT)*block*(1.-.69*joint);
c*=1.+float3(.47,.21,-.06)*hue;
float edgeLight=detail*(1.-smoothstep(1.,3.4,seam))*step(.5,frac(q.y));
c*=.72+patina*.44+.19*edgeLight;
c*=lerp(1.,float3(.42,.47,.56),pool)*(1.-.24*wet);
"""
ROAD="""
// Paired inlaid tram rails and a dressed stone border on the three boulevards.
float dist=min(abs(P.y),min(abs(P.y-11900.),abs(P.y-28600.)));
float track=abs(abs(dist-267.)-76.);
float aa=max(fwidth(dist),.01);
float rail=1.-smoothstep(4.,6.+aa,track);
float bed=1.-smoothstep(11.,14.+aa,track);
c=lerp(c,float3(.045,.043,.041),bed);
c=lerp(c,float3(.46,.34,.21),rail);
float band=1.-smoothstep(10.,16.+aa,abs(dist-603.));
c=lerp(c,float3(.43,.39,.34)*block,band);
"""
COURT="""
float2 r=abs(frac((P.xy+430.)/1320.)-.5)*1320.;
float trim=abs(max(r.x,r.y)-603.);
float frame=1.-smoothstep(8.,11.+fwidth(trim),trim);
c*=lerp(.98,.57,frame);
float mosaic=abs(r.x-r.y)+abs(max(r.x,r.y)-505.);
c=lerp(c,float3(.52,.42,.23),1.-smoothstep(52.,65.,mosaic));
"""
RIPPLE="""
float2 grid=P.xy/76.;
float2 cell=floor(grid);
float2 offset=float2(brush.hash(cell),brush.hash(cell+52.))*.55+.22;
float radius=length(frac(grid)-offset);
float age=frac(T*1.48+brush.hash(cell+21.));
float ring=sin((radius-age*.25)*115.)*exp(-abs(radius-age*.25)*43.)*(1.-age)*rain;
"""
PAVE_NORMAL=RIPPLE+"""
float crown=1.-dot(frac(q)-.5,frac(q)-.5);
float height=lerp(.78*smoothstep(.08,2.4,seam)+grain*.12+id*.38+crown*.68,
                  ring*.38+.034*grain,pool)*detail;
height=lerp(height,drift*2.9+grain*.14*detail,blanket);
""" + RELIEF
FLOW=WEATHER+NOISE+BASIS+RIPPLE+"""
float2 p=P.xy;
float shore=smoothstep(0.,410.,900.-abs(P.x-45900.));
float swell=brush.fbm(p*float2(.0034,.008)-float2(.21,.46)*T);
float2 waveUV=p*float2(.013,.032)+swell*1.58;
float riffle=brush.noise(waveUV+float2(-.52,.65)*T)+.46*brush.noise(waveUV*2.38+T*.77);
float wave=sin(p.y*.035+swell*6.-T*2.2)+.45*sin(dot(p,float2(.027,.052))+T*1.76);
"""
CANAL=FLOW+"""
float fresnel=pow(1.-saturate(dot(N,V)),3.);
float3 light=normalize(ToSun.rgb);
float sparkle=pow(saturate(dot(reflect(-V,N),light)),88.);
float foam=(1.-smoothstep(.0,.065,shore))*(.13+.32*riffle);
float3 body=lerp(float3(.012,.054,.071),float3(.022,.21,.231),saturate(.12+shore*.58+swell*.3));
return lerp(body,float3(.40,.64,.77),fresnel*.83)+foam+sparkle*.51*(1.-.71*Snow)+max(0.,ring)*.54;
"""
CANAL_NORMAL=FLOW+"""
float height=5.*swell+1.72*wave+riffle*3.4+ring*.76;
""" + RELIEF


# Foliar sprays use cutouts and moving tips. Trunks share the mesh but stay rigid.
LEAVES=WEATHER+"""
float2 uv=Tex*2.-1.;
float leaf=step(.46,Finish);
// A terminal leaf and three swept pairs per twig, cut from one wind-weighted card.
float across=abs(uv.x);
float along=Tex.y;
float row=along-.20*across+.025*uv.x;
float axis=frac(row*4.)*2.-1.;
float blade=1.-axis*axis*1.48-pow(abs(across-.48)*1.94,1.46);
float tip=1.-pow(abs(along-.82)*5.4,2.)-across*2.6;
float outline=max(.034-across,max(tip,min(blade,min(row,.75-row)*20.)));
float vein=1.-abs(axis);
"""
LEAF_COLOR=LEAVES+"""
float veinLight=smoothstep(.86,.99,vein)*.21;
float scatter=.71+.42*smoothstep(.2,.83,Tex.y)+veinLight+.28*axis;
float3 base=Paint.rgb*lerp(.79+.12*sin(P.z*.076+P.x*.22),scatter,leaf)*(1.-.18*rain);
float branch=.31*sin(P.x*.025+P.y*.007)+.24*cos(P.z*.021-P.y*.013);
float top=smoothstep(-.07,.85,N.z+.19*leaf+branch+.32*Tex.y);
base*=1.-.48*Snow*leaf;
return lerp(base,float3(.68,.735,.796)*scatter,top*Snow*lerp(.28,.98,leaf));
"""
WIND=WEATHER+"""
float tip=saturate((P.z-175.)*.0013);
float gust=sin(T*1.8+dot(P.xy,float2(.0026,.0039)))+.54*sin(T*3.2-P.x*.007);
float flutter=step(.46,Finish)*Tex.y*sin(T*6.3+dot(P,float3(.08,.029,.033)));
float bend=(1.+rain*.7+Snow*.38)*tip;
return float3(10.*gust+3.5*flutter,4.8*gust,3.2*flutter)*bend;
"""
# Post-tone contours are one-sided so silhouettes don't get a second dark halo.
AIR=WEATHER+"""
float2 uv=GetDefaultSceneTextureUV(Parameters,14);
float2 duv=GetSceneTextureBufferSize(14).zw;
float2 depthUV=GetDefaultSceneTextureUV(Parameters,1);
float2 depthStep=GetSceneTextureBufferSize(1).zw;
float z=max(1.,Zed.r);
float edge=0.;
float3 blur=0.;
float obscured=0.;
[unroll] for(int j=0;j<4;j++){
    float2 v=j==0?float2(0,1):j==1?float2(0,-1):j==2?float2(1,0):float2(-1,0);
    float depth=SceneTextureLookup(ClampSceneTextureUV(depthUV+v*depthStep,1),1,false).r;
    edge=max(edge,(depth-z)/max(z,130.));
    float d2=SceneTextureLookup(ClampSceneTextureUV(depthUV+v*depthStep*3.,1),1,false).r;
    obscured+=smoothstep(4.,42.,z-d2)*(1.-smoothstep(56.,196.,z-d2));
    blur+=SceneTextureLookup(ClampSceneTextureUV(uv+duv*v,14),14,false).rgb;
}
float ink=smoothstep(.013,.059,edge)*(1.-smoothstep(7000.,34000.,z));
float3 col=Scene.rgb+clamp((Scene.rgb-blur*.25)*.15,-.034,.034);
col*=1.-.028*obscured;
col=lerp(col,col*float3(.34,.37,.45),ink*.14);
// Scattering and colour response only. Droplets and snow have their own depth-tested pass.
float sky=smoothstep(96000.,165000.,z);
float3 ungraded=col;
float clouds=saturate(.66*rain+.92*Snow);
float depthKm=min(z*.00001,1.);
float mist=1.-exp(-depthKm*(1.46+1.66*Morning+2.2*rain+5.8*Snow));
float lamps=saturate((col.r-col.b)*2.5)*smoothstep(.44,.89,col.r);
float L=dot(col,float3(.2126,.7152,.0722));
float3 veil=lerp(float3(.65,.76,.88),float3(.93,.79,.68),Morning);
veil=lerp(veil,float3(.93,.55,.39),Sunset);
veil=lerp(veil,float3(.69,.766,.82),clouds);
veil=lerp(veil,float3(.139,.181,.247)+.105*Snow,Night);
float3 shadow=float3(.013,.025,.041)*(1.-smoothstep(.04,.5,L));
col+=shadow*(1.-.41*Night);
col+=float3(.006,.019,.041)*Sunset*(1.-smoothstep(.09,.42,L));
col=lerp(col,col*float3(1.054,1.014,.969),Morning);
col=lerp(col,col*float3(1.045,.955,.89)+float3(.07,.024,.039)*mist,Sunset);
col=lerp(col,col*float3(.795,.879,.96)+float3(.011,.018,.034),Night*(1.-lamps*.87));
col=lerp(col,L*float3(.96,1.,1.06),clouds*.32*(1.-lamps));
col=lerp(col,veil,lerp(.55*mist,.1+.52*clouds,sky)*(1.-.73*lamps));
// Fade to the warm boulevard grade at clear sunset. Keep the live snow and rain response.
float golden=Sunset*(1.-saturate(rain+Snow));
if(golden>0.) {
    float3 graded=col;
    col=ungraded;
    float haze=smoothstep(.42,.91,col.b)*smoothstep(.23,.76,col.r);
    float aerial=smoothstep(2800.,53000.,z);
    float cloudMask=smoothstep(.38,.82,col.r);
    float3 blueSky=col*float3(1.12,.92,1.04)+float3(.106,.051,.096);
    float3 sunlit=col*float3(1.19,.98,.92)+float3(.086,.057,.055);
    col=lerp(col,lerp(blueSky,sunlit,cloudMask),sky);
    float3 amberVeil=lerp(float3(.73,.56,.63),float3(1.,.79,.61),haze);
    col=lerp(col,amberVeil,.32*smoothstep(7900.,52400.,z)*(1.-sky));
    col+=float3(.066,.032,.024)*aerial;
    col+=float3(.03,.016,.042)*(1.-smoothstep(.08,.61,col.g));
    // Amber specular shoulder and warm reflected light in the blue stone shadows.
    float value=dot(col,float3(.25,.62,.13));
    float warm=(1.-.76*sky);
    col*=lerp(1.,float3(1.14,1.015,.93),warm);
    col+=warm*float3(.13,.010,-.082)*smoothstep(.28,.88,value);
    col+=warm*float3(.036,.012,.003)*(1.-smoothstep(.08,.48,value));
    col=lerp(graded,col,golden);
}
return saturate(col);
"""


def lighting_collection():
    # Append without changing the GUIDs of the existing scalar parameters.
    root='/Game/PCSP/Canal'
    name='MPC_Canal'
    asset=(lib.load_asset(root+'/'+name) if lib.does_asset_exist(root+'/'+name)
           else tools.create_asset(name,root,u.MaterialParameterCollection,u.MaterialParameterCollectionFactoryNew()))
    dirty=False
    for prop,cls,required,default in [
            ('scalar_parameters',u.CollectionScalarParameter,('Snow','Sunset','Night','Morning'),0.),
            ('vector_parameters',u.CollectionVectorParameter,('ToSun',),SUN)]:
        params=list(asset.get_editor_property(prop))
        existing={str(p.get_editor_property('parameter_name')) for p in params}
        changed=False
        for key in required:
            # The saved editor map opens at sunset. ACanalWeather takes over in Play.
            value=1. if key=='Sunset' else default
            if key not in existing:
                param=cls()
                param.set_editor_properties(dict(parameter_name=key,default_value=value))
                params.append(param)
                changed=True
            elif key in ('ToSun','Sunset'):
                param=next(p for p in params if str(p.get_editor_property('parameter_name'))==key)
                if param.get_editor_property('default_value')!=value:
                    param.set_editor_property('default_value',value)
                    changed=True
        if changed:
            asset.set_editor_property(prop,params)
            dirty=True
    if dirty:
        assert lib.save_loaded_asset(asset,False)
    return asset


def weather_collection():
    name='MPC_VictoriaWeather'
    path=ROOT+'/'+name
    if lib.does_asset_exist(path):
        return lib.load_asset(path)
    asset=tools.create_asset(name,ROOT,u.MaterialParameterCollection,u.MaterialParameterCollectionFactoryNew())
    rain=u.CollectionScalarParameter()
    rain.set_editor_property('parameter_name','Rain')
    rain.set_editor_property('default_value',-1.)
    asset.set_editor_property('scalar_parameters',[rain])
    assert lib.save_loaded_asset(asset,False)
    return asset


# Analytic view-ray distances to rising puffs inside a fixed 10 x 10 x 15 m box.
# One translucent draw per chimney. The seed stays attached to the pot.
STEAM=WEATHER+NOISE+"""
float3 local=P-Center+float3(0.,0.,750.);
float phase=brush.hash(floor(Center.xy)) * 32.;
float time=T*.21+phase;
float density=0.;
float gust=sin(T*1.8+dot(Center.xy,float2(.0026,.0039)));
[unroll] for(int i=0;i<14;i++){
    float age=frac(time+i/14.);
    float size=48.+age*177.;
    float3 pos=float3((156.+rain*76.+29.*gust)*age*age+29.*age*sin(age*11.+phase+T),
                      age*(71.+48.*cos(phase+age*13.+T*.83)),age*1220.);
    float3 d=local-pos;
    float along=dot(d,V);
    float3 r=(d-V*along)/size;
    r.z*=.62;
    float falloff=saturate(1.-dot(r,r));
    density+=falloff*falloff*smoothstep(0.,.10,age)*(1.-smoothstep(.18,.99,age));
}
float3 mid=local-V*dot(local,V);
float2 st=mid.xy+float2(.62,.44)*mid.z;
float curls=brush.fbm(st*.018-float2(.93,1.21)*T+phase);
return saturate(density*(.02+.23*curls))*(1.-rain*.48);
"""


def material(name,weather,base=None,normal=None,rough=None,glow=None,kind='surface'):
    path=ROOT+'/'+name
    mat=(lib.load_asset(path) if lib.does_asset_exist(path)
         else tools.create_asset(name,ROOT,u.Material,u.MaterialFactoryNew()))
    edit.delete_all_material_expressions(mat)
    nodes={}

    def source(key,cls,**values):
        node=edit.create_material_expression(mat,cls,-1050,len(nodes)*175)
        for prop,value in values.items():
            node.set_editor_property(prop,value)
        nodes[key]=(node,'')

    source('T',u.MaterialExpressionTime)
    source('Weather',u.MaterialExpressionCollectionParameter,collection=weather,parameter_name='Rain')
    if kind!='steam':
        lighting=lighting_collection()
        for parameter in ('Sunset','Night','Snow','Morning','ToSun'):
            source(parameter,u.MaterialExpressionCollectionParameter,collection=lighting,parameter_name=parameter)
    if kind=='air':
        mat.set_editor_property('material_domain',u.MaterialDomain.MD_POST_PROCESS)
        mat.set_editor_property('blendable_location',u.BlendableLocation.BL_SCENE_COLOR_AFTER_TONEMAPPING)
        source('Scene',u.MaterialExpressionSceneTexture,scene_texture_id=u.SceneTextureId.PPI_POST_PROCESS_INPUT0)
        source('Zed',u.MaterialExpressionSceneTexture,scene_texture_id=u.SceneTextureId.PPI_SCENE_DEPTH)
    else:
        mat.set_editor_property('tangent_space_normal',False)
        source('P',u.MaterialExpressionWorldPosition)
        source('N',u.MaterialExpressionPixelNormalWS)
        source('V',u.MaterialExpressionCameraVectorWS)
    if kind=='steam':
        mat.set_editor_properties(dict(blend_mode=u.BlendMode.BLEND_TRANSLUCENT,
                                       shading_model=u.MaterialShadingModel.MSM_UNLIT))
        source('Center',u.MaterialExpressionObjectPositionWS)
    if kind=='field':
        mat.set_editor_properties(dict(two_sided=True,blend_mode=u.BlendMode.BLEND_TRANSLUCENT,
                                       shading_model=u.MaterialShadingModel.MSM_DEFAULT_LIT))
        # Volumetric non-directional translucency receives nearby lamp light.
        base='return float3(.63,.67,.72)*(.38+.62*Snow);'
        source('Eye',u.MaterialExpressionCameraPositionWS)
    if kind in ('house','tree','field'):
        source('Tex',u.MaterialExpressionTextureCoordinate)
        source('Paint',u.MaterialExpressionVertexColor)
        nodes['Finish']=(nodes['Paint'][0],'A')

    def output(body,prop,y,scalar=False):
        if not body:
            return
        keys=[k for k in nodes if k not in ('N','V') or (kind=='steam' and k=='V') or prop in (mp.MP_BASE_COLOR,mp.MP_EMISSIVE_COLOR)]
        shader=edit.create_material_expression(mat,u.MaterialExpressionCustom,-530,y)
        pins=[]
        for k in keys:
            pin=u.CustomInput()
            pin.set_editor_property('input_name',k)
            pins.append(pin)
        shader.set_editor_properties(dict(code=body,description=str(prop),
                output_type=(u.CustomMaterialOutputType.CMOT_FLOAT1 if scalar else u.CustomMaterialOutputType.CMOT_FLOAT3),
                inputs=pins))
        for k in keys:
            if not edit.connect_material_expressions(*nodes[k],shader,k):
                raise RuntimeError(name+' '+k)
        if not edit.connect_material_property(shader,'',prop):
            raise RuntimeError(str(prop))

    if kind=='steam':
        output(STEAM,mp.MP_OPACITY,800,True)
    if kind=='field':
        import victorian_precipitation as precipitation
        output(WEATHER+precipitation.OPACITY,mp.MP_OPACITY,800,True)
        output(WEATHER+precipitation.VERTEX,mp.MP_WORLD_POSITION_OFFSET,1000)
    if kind=='tree':
        mat.set_editor_properties(dict(two_sided=True,blend_mode=u.BlendMode.BLEND_MASKED))
        output(LEAVES+'return lerp(1.,step(0.,outline),leaf);',mp.MP_OPACITY_MASK,800,True)
        output(WIND,mp.MP_WORLD_POSITION_OFFSET,1000)
    if kind=='house':
        output('return abs(Finish-.6)<.03 ? .71 : .0;',mp.MP_METALLIC,920,True)
    output(base,mp.MP_BASE_COLOR,0)
    output(normal,mp.MP_NORMAL,250)
    output(rough,mp.MP_ROUGHNESS,470,True)
    output(glow,mp.MP_EMISSIVE_COLOR,680)
    edit.layout_material_expressions(mat)
    if not lib.save_loaded_asset(mat,False):
        raise RuntimeError(path)
    return mat


def steam_material(weather):
    return material('M_Steam',weather,glow=WEATHER+'return float3(.91,.98,1.08)*(1.-rain*.49);',
                    kind='steam')


def make_materials(rebuild_steam=True):
    weather=weather_collection()
    mats={'Steam':steam_material(weather) if rebuild_steam else lib.load_asset(ROOT+'/M_Steam'),
          'House':material('M_PaintedStone',weather,FACADE,FACADE_NORMAL,ROUGH,EMISSION,'house'),
          'Air':material('M_VictoriaAtmosphere',weather,glow=AIR,kind='air'),
          'Tree':material('M_Linden',weather,LEAF_COLOR,rough=WEATHER+'return .69-rain*.3;',
                          glow=WEATHER+'return Paint.rgb*(.06+(.19+.19*(1.-rain)*Tex.y)*step(.46,Finish))*(1.-.93*Snow);',kind='tree'),
          'Water':material('M_Canal',weather,CANAL,CANAL_NORMAL,WEATHER+'return .115+.13*rain;')}
    for key,tile,tint in [('Road','38,21','.283,.169,.114'),('Walk','78,43','.45,.346,.285'),
                          ('Court','52,30','.37,.25,.195'),('Trim','110,46','.65,.54,.405')]:
        defs=PAVING.replace('TILES',tile).replace('TRACK_MASK',TRACK_MASK if key=='Road' else '')
        code=defs+PAVE_COLOR.replace('TINT',tint)+{'Road':ROAD,'Court':COURT}.get(key,'')+SNOW_PAVING
        mats[key]=material('M_'+key,weather,code,defs+PAVE_NORMAL,defs+'return lerp(lerp(.71-.45*polish+.13*joint,.105+.042*grain,pool),.87,blanket);',
                           defs+'return float3(.057,.073,.094)*Night*blanket;')
    return mats
