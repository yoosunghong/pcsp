"""Build vertex-animated crowd meshes from Blender skin weights."""
from collections import Counter
from itertools import combinations

import bpy
import json


def export_proxy(obj, path, ratio):
    # Collapse details in bind pose. Carry separate left/right swing weights
    # through decimation and preserve the UV seams on the resulting triangles.
    mod=obj.modifiers.new('Crowd','DECIMATE')
    mod.ratio=ratio
    deps=bpy.context.evaluated_depsgraph_get()
    proxy=obj.evaluated_get(deps).to_mesh()
    proxy.calc_loop_triangles()
    verts,uv,colors,triangles=[],[],[],[]
    lookup={}
    edges=Counter()
    for tri in proxy.loop_triangles:
        face=[]
        for loop in tri.loops:
            vertex=proxy.vertices[proxy.loops[loop].vertex_index]
            tex=tuple(proxy.uv_layers.active.data[loop].uv)
            key=(vertex.index,tex)
            if key not in lookup:
                lookup[key]=len(verts)
                x,y,z=vertex.co
                verts.append((-y,x,z))
                uv.append(tex)
                swing=0.
                for group in vertex.groups:
                    joint=obj.vertex_groups[group.group].name
                    d=1 if joint.endswith('R') or joint.startswith('RightHand') else -1
                    if joint.startswith(('Thigh','Knee','Foot','Toe')):
                        swing+=d*group.weight*min(1,max(0,(92-z)/83))
                    if joint.startswith(('Arm','Elbow','Wrist','LeftHand','RightHand')):
                        swing-=d*group.weight*min(.68,max(0,(136-z)/93))
                colors.append((max(0,swing),max(0,-swing),max(0,1-z/49),1.))
            face.append(lookup[key])
        # Geometry Script rejects a third face on an edge. Preserve the
        # triangle and its UV/animation data as a separate island.
        face_edges = list(combinations(sorted(face), 2))
        if any(edges[edge] >= 2 for edge in face_edges):
            for channel in (verts, uv, colors):
                channel.extend([channel[i] for i in face])
            face = list(range(len(verts)-3, len(verts)))
        else:
            edges.update(face_edges)
        triangles.append(face)
    path.write_text(json.dumps([verts,triangles,uv,colors]))
    print('Crowd',path.stem,len(triangles))
