"""One translucent draw. Each quad stores its rest centre, layer and three random seeds."""
import random
import unreal as u

# Box side in cm and number of particles. Alpha selects a layer.
LAYERS = ((1800, 2400), (4400, 8400), (9000, 16500))

# Switch each particle separately so a rain-to-snow change produces a brief mix.
PHASE = """
float total=saturate(Snow+rain);
float threshold=(.01+.98*frac(Paint.g*17.39+Paint.b*7.1))*total;
bool ice=Snow>threshold;
"""

VERTEX = PHASE+"""
float2 q=2.*Tex-1.;
float3 centre=P-float3(q*2.,0.);
float box=Finish<.25 ? 1800. : Finish<.75 ? 4400. : 9000.;
float a=Paint.r, b=Paint.g, c=Paint.b;
float phase=6.283185*b+T*(.76+1.42*a);
float3 flow=float3(54.+38.*b,-24.+9.*a,-76.-106.*c);
float3 drift=float3(32.*sin(phase)+51.*sin(T*.72+centre.y*.003),
                    33.*cos(phase*.81)+19.*sin(T*1.32),9.*cos(phase));
float3 fall=float3(135.+80.*a,-56.,-1090.-585.*b);
float3 advected=centre+(ice ? T*flow+drift : T*fall+drift*.16);
// Wrap relative to the eye but advect in absolute space. Fade at all six faces.
float3 rel=(frac((advected-Eye)/box+.5)-.5)*box;
float3 edge=abs(rel)/box;
float fade=1.-smoothstep(.39,.5,max(edge.x,max(edge.y,edge.z)));
float d=length(rel);
float3 ray=normalize(rel+.0001);
float3 axis=ice ? float3(-.23+.32*sin(phase),.18*cos(phase),1.) : normalize(-fall);
float3 right=normalize(cross(ray,axis)+.00001);
float3 up=cross(right,ray);
float scale=.76+2.4*a*a;
float nearBlur=1.-smoothstep(80.,350.,d);
float w=ice ? max(scale*(.74+.24*cos(phase)),d*.00184)+nearBlur*1.72 : max(.32,d*.00076);
float h=ice ? max(scale*(1.18+.35*b),d*.00224)+nearBlur*1.4 : (9.+14.*c)*length(cross(ray,axis));
return (Eye-P)+rel+fade*(right*q.x*w+up*q.y*h);
"""

OPACITY = PHASE+"""
float2 q=Tex*2.-1.;
float d=length(P-Eye);
float focus=smoothstep(42.,295.,d);
float visible=smoothstep(32.,84.,d)*(1.-smoothstep(2850.,5450.,d));
float glint=.77+.22*sin(T*(1.8+Paint.b)+Paint.g*29.);
float density=.38+.59*Paint.r;
float soft=exp2(-dot(q,q)*(3.8+1.9*Paint.g))*(1.-smoothstep(.63,1.,dot(q,q)));
float crystal=soft*glint*density*lerp(.15,1.,focus)*lerp(1.,.63,smoothstep(880.,3880.,d));
float drop=exp2(-q.x*q.x*6.)*(1.-smoothstep(.01,1.,abs(q.y)))*(.15+.32*Paint.g);
return visible*total*(ice ? crystal : drop);
"""

COLOR = PHASE+"""
float3 sky=lerp(float3(1.29,1.49,1.72),float3(.55,.69,.86),Night);
sky+=Morning*float3(.24,.12,.01)+Sunset*float3(.49,.12,-.23);
return sky*(.65+.51*Paint.b)*(ice ? 1. : .56);
"""


def build_field(root, material):
    rng=random.Random(43507)
    vertices,triangles,uv,colors=[],[],[],[]
    for layer,(side,count) in enumerate(LAYERS):
        for _ in range(count):
            x,y,z=[(rng.random()-.5)*side for _ in range(3)]
            idx=len(vertices)
            vertices.extend([(x-2,y-2,z),(x+2,y-2,z),(x+2,y+2,z),(x-2,y+2,z)])
            triangles.extend([(idx,idx+2,idx+1),(idx,idx+3,idx+2)])
            uv.extend([(0,0),(1,0),(1,1),(0,1)])
            colors.extend([(rng.random(),rng.random(),rng.random(),layer*.5)]*4)
    data=u.GeometryScriptSimpleMeshBuffers(vertices=vertices,triangles=triangles,uv0=uv,vertex_colors=colors)
    dynamic=u.DynamicMesh()
    dynamic.append_buffers_to_mesh(data)
    path=root+'/SM_Precipitation'
    lib=u.EditorAssetLibrary
    if lib.does_asset_exist(path):
        mesh=lib.load_asset(path)
        opts=u.GeometryScriptCopyMeshToAssetOptions(enable_recompute_normals=True,enable_recompute_tangents=True)
        _,result=u.GeometryScript_AssetUtils.copy_mesh_to_static_mesh(dynamic,mesh,opts,u.GeometryScriptMeshWriteLOD())
    else:
        opts=u.GeometryScriptCreateNewStaticMeshAssetOptions(enable_recompute_normals=True,
                        enable_recompute_tangents=True,enable_collision=False,enable_nanite=False)
        mesh,result=u.GeometryScript_NewAssetUtils.create_new_static_mesh_asset_from_mesh(dynamic,path,opts)
    assert result==u.GeometryScriptOutcomePins.SUCCESS
    mesh.set_material(0,material)
    assert lib.save_loaded_asset(mesh,False)
