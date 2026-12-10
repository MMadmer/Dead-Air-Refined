# Copyright (c) 2026 Grizzly
# Released under the MIT licence, see License.txt
"""The leaves of The Grove's twig meshes, as the tree converter will meet them (tools/trees/grove/grove_convert.py,
twig_parts): every connected part of a twig mesh with its material, and for a leaf its size in metres and where its
petiole and its tip lie on the atlas (pixels, y down).

    blender --background --factory-startup --python leaf_twig_dump.py -- <out.json> <twig.blend> [<twig.blend> ...]
"""
import json
import os
import sys

import bpy
import numpy as np

args = sys.argv[sys.argv.index('--') + 1:]
OUT, FILES = args[0], args[1:]
result = {}
for path in FILES:
    bpy.ops.wm.open_mainfile(filepath=path)
    twig = {}
    for ob in bpy.data.objects:
        if ob.type != 'MESH':
            continue
        me = ob.data
        me.calc_loop_triangles()
        if not me.uv_layers:
            continue
        uvl = me.uv_layers.active.data
        v = np.array([x.co[:] for x in me.vertices], float)
        n = len(v)
        parent = list(range(n))

        def find(a):
            while parent[a] != a:
                parent[a] = parent[parent[a]]
                a = parent[a]
            return a

        for p in me.polygons:
            vs = list(p.vertices)
            r = find(vs[0])
            for x in vs[1:]:
                parent[find(x)] = r
        comps = {}
        for p in me.polygons:
            comps.setdefault(find(p.vertices[0]), []).append(p.index)
        mats = [m.name if m else '' for m in me.materials]
        images = {}
        for m in me.materials:
            if m and m.use_nodes:
                images[m.name] = sorted({os.path.basename(bpy.path.abspath(nd.image.filepath))
                                         for nd in m.node_tree.nodes if nd.type == 'TEX_IMAGE' and nd.image})
        # (The stem: the largest part whose material is not a leaf's.)
        parts = []
        for polys in comps.values():
            mi = me.polygons[polys[0]].material_index
            vid = sorted({i for pi in polys for i in me.polygons[pi].vertices})
            uv = {}
            for pi in polys:
                for li in me.polygons[pi].loop_indices:
                    uv[me.loops[li].vertex_index] = uvl[li].uv[:]
            parts.append(dict(mat=mats[mi] if mi < len(mats) else '', vid=vid, uv=uv, polys=len(polys)))
        # (A wood material is a twig's; where a twig has no other (a fir), its largest part is the stem.)
        is_wood = lambda m: 'twig' in m.lower() and 'lea' not in m.lower()
        wood = [k for k, p in enumerate(parts) if is_wood(p['mat'])]
        if len(wood) == len(parts) or not wood:
            wood = [max(range(len(parts)), key=lambda k: len(parts[k]['vid']))]
        stem = v[max((parts[k] for k in wood), key=lambda p: len(p['vid']))['vid']]
        leaves = []
        for k, p in enumerate(parts):
            if k in wood:
                continue
            pv = v[p['vid']]
            c = pv.mean(0)
            _, sv, vt = np.linalg.svd(pv - c, full_matrices=False)
            ax = vt[0]
            a1 = (pv - c) @ ax
            a2 = (pv - c) @ vt[1]
            e0, e1 = pv[np.argmin(a1)], pv[np.argmax(a1)]
            d0 = np.min(np.linalg.norm(stem - e0, axis=1))
            d1 = np.min(np.linalg.norm(stem - e1, axis=1))
            ib, it = (p['vid'][int(np.argmin(a1))], p['vid'][int(np.argmax(a1))])
            if d1 < d0:
                ib, it = it, ib
            uvs = np.array(list(p['uv'].values()))
            leaves.append(dict(mat=p['mat'], polys=p['polys'], len=float(a1.max() - a1.min()),
                               wid=float(a2.max() - a2.min()), round=float(sv[0] / max(np.sqrt(len(pv)), 1.0)),
                               uv_box=[float(uvs[:, 0].min()), float(uvs[:, 1].min()), float(uvs[:, 0].max()),
                                       float(uvs[:, 1].max())],
                               uv_base=list(p['uv'][ib]), uv_tip=list(p['uv'][it])))
        twig[ob.name] = dict(mats=mats, images=images, leaves=leaves, parts=len(parts), verts=n)
    result[os.path.basename(path)] = twig
    print('[dump] %s: %d objects' % (os.path.basename(path), len(twig)), flush=True)
with open(OUT + '.tmp', 'w') as f:
    json.dump(result, f)
os.replace(OUT + '.tmp', OUT)
