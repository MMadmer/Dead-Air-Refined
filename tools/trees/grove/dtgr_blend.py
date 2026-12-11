# Copyright (c) 2026 Grizzly
# Released under the MIT licence, see License.txt
"""A grown tree (.dtgr) as a Blender scene made the way the game draws it, with the project's master texture sets.

Runs inside Blender:
  blender --background --factory-startup --python dtgr_blend.py -- <tree.dtgr> <out.blend> [--sid <species>]
  blender --background --factory-startup --python dtgr_blend.py -- --all [<out dir>]

The scene holds two objects: `wood` (a tube per axis, bark tiled in metres, the lower bark blended into the upper one
over the species' bark zone) and `leaves` (one quad per leaf, laid so that the layer's blade lands on the element at
its own proportions, as the game's evened layers draw it - tools/shrubs/textures/build_arrays.py evened -, the layer
and the mirror picked as r3/da_shrub_common.h shrub_leaf_layer and da_shrub_leaf_vs.h do, over a hash of the leaf's
index: the game's comes from its generator). A grown tree's leaves are its species' branch card (the converter, convert/):
each quad wears the card layer. The images are linked by absolute path, nothing is packed.
The asset source is DAR_ASSETS, else Dead-Air-Refined_Assets beside the repository's folder.
"""
import argparse
import json
import math
import os
import re
import sys
import time

import bpy
import numpy as np

REPO = os.path.abspath(os.path.join(os.path.dirname(os.path.abspath(__file__)), '..', '..', '..'))
ASSETS = os.environ.get('DAR_ASSETS') or os.path.normpath(os.path.join(REPO, '..', '..', 'Dead-Air-Refined_Assets'))
TREES_SRC = os.path.join(ASSETS, 'source', 'gamedata', 'meshes', 'da', 'trees')
LEAF_ROOT = os.path.join(ASSETS, 'work', 'trees', 'textures', 'leaf')
BARK_ROOT = os.path.join(ASSETS, 'work', 'trees', 'textures', 'bark')
DEFAULT_OUT = os.path.join(ASSETS, 'work', 'trees', 'grove')
GROWN_JSON = os.path.join(REPO, 'tools', 'trees', 'grove', 'grown.json')
TREE_LAYERS = os.path.join(REPO, 'tools', 'shrubs', 'textures', 'out', 'tree_layers.json')
TREES_LTX = os.path.join(REPO, 'packaging', 'dead-air-x64', 'compatibility', 'gamedata', 'configs',
                         'dead_air_x64_trees.ltx')

# The quad of a layer's square: the blade spans u 0.03..0.97 and v 0.016..0.984 of it.
BLADE_U = 0.94
BLADE_V = 0.968
BLADE_V0 = 0.016

AXES_DTYPE = np.dtype([('parent', '<i4'), ('level', '<u4'), ('attach', '<f4'), ('first', '<u4'), ('count', '<u4'),
                       ('flags', '<u4')])
LEAF_DTYPE = np.dtype([('base', '<f4', 3), ('dir', '<f4', 3), ('side', '<f4', 3), ('len', '<f4'), ('wid', '<f4'),
                       ('axis', '<u4'), ('s', '<f4')])


def read_dtgr(path):
    with open(path, 'rb') as f:
        data = f.read()
    magic, version, n_axes, n_points, n_leaves = np.frombuffer(data, '<u4', 5, 0)[[0, 1, 2, 3, 4]]
    if data[:4] != b'DTGR' or version != 3:
        raise SystemExit(f'{path}: not a version 3 .dtgr file')
    at = 32
    axes = np.frombuffer(data, AXES_DTYPE, n_axes, at)
    at += 24 * n_axes
    points = np.frombuffer(data, '<f4', 4 * n_points, at).reshape(-1, 4)
    at += 16 * n_points
    leaves = np.frombuffer(data, LEAF_DTYPE, n_leaves, at)
    return axes, points, leaves


def to_blender(p):
    # The engine's y up to Blender's z up (the swap the converter's toEngine makes, its own inverse).
    return np.asarray(p)[..., [0, 2, 1]]


def load_json(path):
    with open(path, encoding='utf-8') as f:
        return json.load(f)


class Library:
    """What the project knows of a species: its leaf layers, its barks and its bark zone."""

    def __init__(self):
        photo = load_json(os.path.join(LEAF_ROOT, 'layers.json'))
        self.leaf_layers = photo['species']
        self.aspect = {r['name']: r['length_cm'] / r['width_cm'] for r in photo['layers']}
        self.tree_layers = load_json(TREE_LAYERS)
        self.bark_by_index = {v['index']: k for k, v in self.tree_layers['bark_types'].items()}
        self.bark_metres = {b['name']: b['metres'] for b in load_json(os.path.join(BARK_ROOT, 'layers.json'))}
        self.zones = self.read_zones()
        self.images = {}
        self.leaves = load_json(GROWN_JSON).get('leaves', {})

    @staticmethod
    def read_zones():
        zones, cur = {}, None
        with open(TREES_LTX, encoding='utf-8', errors='replace') as f:
            for line in f:
                line = line.split(';')[0].strip()
                if line.startswith('['):
                    cur = {}
                elif cur is not None and '=' in line:
                    key, val = (s.strip() for s in line.split('=', 1))
                    cur[key] = val
                    if key == 'name':
                        zones[val] = cur
        return zones

    def image(self, path, colour):
        img = self.images.get(path)
        if img is None:
            img = bpy.data.images.load(path, check_existing=True)
            img.colorspace_settings.name = 'sRGB' if colour else 'Non-Color'
            img.alpha_mode = 'STRAIGHT' if colour else 'NONE'
            self.images[path] = img
        return img

    def leaf_set(self, sid, which=None):
        """(master path stem, [layer names]) of a species, or None when it has no master set of its own.

        `which` is what grown.json's `leaves` says the grown leaves draw: leaf, leaflet or whole (the leaf layers of a
        compound species); left out, the species' leaflets, needles or leaves, in that order.
        """
        entry = self.leaf_layers.get(sid)
        if not entry or 'layers' not in entry:
            return None
        layers = entry['layers']
        if which:
            names = layers.get('leaf' if which == 'whole' else which)
        else:
            names = layers.get('leaflet') or layers.get('needles') or layers.get('leaf')
        stem = os.path.join(LEAF_ROOT, 'pbr', sid, sid + '_leaf')
        if not names or not os.path.isfile(stem + '.png'):
            return None
        return stem, names

    def card_set(self, sid):
        """(master path stem, [the card layer's name]) of a species, or None when its master set holds no card."""
        entry = self.leaf_layers.get(sid)
        names = (entry or {}).get('layers', {}).get('card')
        stem = os.path.join(LEAF_ROOT, 'pbr', sid, sid + '_leaf')
        if not names or not os.path.isfile(stem + '.png'):
            return None
        if names[0] not in load_json(os.path.join(LEAF_ROOT, 'pbr', sid, 'atlas.json'))['cells']:
            return None
        return stem, names[:1]

    def bark_set(self, sid):
        """(lower name, upper name or None, zone (a, b, mode) or None) of a species."""
        entry = self.tree_layers['species'].get(sid)
        if not entry:
            return None
        low = self.bark_by_index.get(entry['bark'])
        up = self.bark_by_index.get(entry['bark_upper'])
        if low is None:
            return None
        zone = self.zones.get(sid)
        if up == low or up is None or not zone or 'bark_zone' not in zone:
            return low, None, None
        a, b = (float(x) for x in zone['bark_zone'].split(','))
        return low, up, (a, b, zone.get('bark_zone_mode', 'share'))


# -- geometry ---------------------------------------------------------------------------------------------------

def tube_sides(r):
    return 8 if r < 0.02 else 10 if r < 0.08 else 12


def build_wood(axes, points):
    """Vertices, quads, uv (metres: round the stem, along the axis), normals and heights of every axis as a tube."""
    pos = to_blender(points[:, :3].astype(np.float64))
    rad = points[:, 3].astype(np.float64)
    verts, normals, uvs, quads = [], [], [], []
    base = 0
    for ax in axes:
        f, c = int(ax['first']), int(ax['count'])
        p, r = pos[f:f + c], rad[f:f + c]
        if c < 2:
            continue
        ns = tube_sides(r.max())
        d = np.diff(p, axis=0)
        seg = np.linalg.norm(d, axis=1)
        d = d / np.maximum(seg, 1e-9)[:, None]
        t = np.empty_like(p)
        t[0], t[-1] = d[0], d[-1]
        t[1:-1] = d[:-1] + d[1:]
        t /= np.maximum(np.linalg.norm(t, axis=1), 1e-9)[:, None]
        # A frame from one reference direction per axis: the world axis the axis points along least.
        ref = np.zeros(3)
        ref[np.argmin(np.abs(p[-1] - p[0]))] = 1.0
        n = np.cross(t, ref)
        bad = np.linalg.norm(n, axis=1) < 1e-6
        if bad.any():
            n[bad] = np.cross(t[bad], np.roll(ref, 1))
        n /= np.maximum(np.linalg.norm(n, axis=1), 1e-9)[:, None]
        b = np.cross(t, n)
        a = np.linspace(0.0, 2 * math.pi, ns + 1)
        s = np.concatenate([[0.0], np.cumsum(seg)])
        if (r[1:] > r[:-1]).any():
            # The reader ends a segment on the smaller of its two radii, so a segment gets rings of its own.
            idx = np.repeat(np.arange(c - 1), 2) + np.tile([0, 1], c - 1)
            rr = np.empty(2 * (c - 1))
            rr[0::2], rr[1::2] = r[:-1], np.minimum(r[:-1], r[1:])
            step = 2
        else:
            idx, rr, step = np.arange(c), r, 1
        pairs = np.arange(c - 1)[:, None]
        pp, nn, bb, ss = p[idx], n[idx], b[idx], s[idx]
        dirs = nn[:, None, :] * np.cos(a)[None, :, None] + bb[:, None, :] * np.sin(a)[None, :, None]
        verts.append((pp[:, None, :] + rr[:, None, None] * dirs).reshape(-1, 3))
        normals.append(dirs.reshape(-1, 3))
        u = np.linspace(0.0, 1.0, ns + 1)[None, :] * (2 * math.pi * rr)[:, None]
        uvs.append(np.stack([u, np.broadcast_to(ss[:, None], u.shape)], axis=-1).reshape(-1, 2))
        ring = (pairs * step)[:, :, None] * (ns + 1) + np.arange(ns)[None, None, :] + base
        ring = ring.reshape(-1, ns)
        quads.append(np.stack([ring, ring + 1, ring + ns + 2, ring + ns + 1], axis=-1).reshape(-1, 4))
        base += len(idx) * (ns + 1)
    return (np.concatenate(verts), np.concatenate(normals), np.concatenate(uvs), np.concatenate(quads))


def build_leaves(leaves, cells, aspects):
    """Four vertices and a quad per leaf, its uv the rect of the layer it wears. A layer of other proportions than the
    element (aspects: each cell's length over width, None for the element's own) is drawn at its own: a narrower one
    across the element's middle, a broader one shortened toward the petiole."""
    n = len(leaves)
    base = to_blender(leaves['base'].astype(np.float64))
    dr = to_blender(leaves['dir'].astype(np.float64))
    side = to_blender(leaves['side'].astype(np.float64))
    # (The game's leaf hash is a byte; shrub_leaf_layer and the mirror read it the same way.)
    idx = np.arange(n, dtype=np.uint64)
    h = ((((idx * np.uint64(2654435761)) >> np.uint64(11)) & np.uint64(255)).astype(np.float64) + 0.5) / 256.0
    pick = np.minimum(np.floor(np.modf(h * 5.37)[0] * len(cells)), len(cells) - 1).astype(np.int64)
    mirror = np.modf(h * 11.3)[0] < 0.5
    target = np.mean([a for a in aspects if a]) if any(aspects) else 1.0
    s = np.array([target / a if a else 1.0 for a in aspects])[pick]
    ku, kv = np.minimum(s, 1.0)[:, None], np.minimum(1.0 / s, 1.0)[:, None]
    length = leaves['len'].astype(np.float64)[:, None] / BLADE_V * kv
    width = leaves['wid'].astype(np.float64)[:, None] / BLADE_U * ku
    origin = base - dr * (BLADE_V0 * length)
    half = side * (width / 2)
    far = origin + dr * length
    v = np.stack([origin - half, origin + half, far + half, far - half], axis=1)
    rect = np.asarray(cells, np.float64)[pick]
    u0, v0, u1, v1 = rect[:, 0], rect[:, 1], rect[:, 2], rect[:, 3]
    u0, u1 = np.where(mirror, u1, u0), np.where(mirror, u0, u1)
    # (v runs down the picture in the atlas, up in Blender.)
    uv = np.stack([np.stack([u0, 1 - v0], 1), np.stack([u1, 1 - v0], 1),
                   np.stack([u1, 1 - v1], 1), np.stack([u0, 1 - v1], 1)], axis=1)
    return v.reshape(-1, 3), uv.reshape(-1, 2)


def make_mesh(name, verts, quads, uv_name, uv, attrs=None, normals=None):
    mesh = bpy.data.meshes.new(name)
    nv, nq = len(verts), len(quads)
    mesh.vertices.add(nv)
    mesh.vertices.foreach_set('co', verts.astype(np.float32).ravel())
    mesh.loops.add(nq * 4)
    mesh.loops.foreach_set('vertex_index', quads.astype(np.int32).ravel())
    mesh.polygons.add(nq)
    mesh.polygons.foreach_set('loop_start', np.arange(nq, dtype=np.int32) * 4)
    mesh.update(calc_edges=True)
    layer = mesh.uv_layers.new(name=uv_name)
    layer.data.foreach_set('uv', uv.astype(np.float32)[quads.ravel()].ravel() if len(uv) == nv else uv.ravel())
    for key, val in (attrs or {}).items():
        a = mesh.attributes.new(key, 'FLOAT', 'POINT')
        a.data.foreach_set('value', val.astype(np.float32))
    mesh.polygons.foreach_set('use_smooth', np.ones(nq, bool))
    if normals is not None:
        mesh.normals_split_custom_set_from_vertices(normals.astype(np.float32).tolist())
    return mesh


# -- materials --------------------------------------------------------------------------------------------------

def tex_node(nt, img, uv_socket, loc):
    n = nt.nodes.new('ShaderNodeTexImage')
    n.image = img
    n.interpolation = 'Linear'
    n.extension = 'REPEAT'
    n.location = loc
    nt.links.new(uv_socket, n.inputs['Vector'])
    return n


def math_node(nt, op, a=None, b=None, c=None, loc=(0, 0)):
    n = nt.nodes.new('ShaderNodeMath')
    n.operation = op
    n.location = loc
    for i, v in enumerate((a, b, c)):
        if v is None:
            continue
        if isinstance(v, (int, float)):
            n.inputs[i].default_value = v
        else:
            nt.links.new(v, n.inputs[i])
    return n.outputs[0]


def mix_color(nt, fac, a, b, loc=(0, 0)):
    n = nt.nodes.new('ShaderNodeMix')
    n.data_type = 'RGBA'
    n.location = loc
    if isinstance(fac, (int, float)):
        n.inputs[0].default_value = fac
    else:
        nt.links.new(fac, n.inputs[0])
    nt.links.new(a, n.inputs[6])
    nt.links.new(b, n.inputs[7])
    return n.outputs[2]


def normal_from_map(nt, rgb, uv_name, loc=(0, 0)):
    """The game's normal map (X along +U, Y down the picture, Z rebuilt) as Blender's tangent normal."""
    sep = nt.nodes.new('ShaderNodeSeparateColor')
    sep.location = loc
    nt.links.new(rgb, sep.inputs[0])
    x = math_node(nt, 'MULTIPLY_ADD', sep.outputs[0], 2.0, -1.0, loc)
    y = math_node(nt, 'MULTIPLY_ADD', sep.outputs[1], -2.0, 1.0, loc)
    sq = math_node(nt, 'ADD', math_node(nt, 'MULTIPLY', x, x), math_node(nt, 'MULTIPLY', y, y))
    z = math_node(nt, 'SQRT', math_node(nt, 'SUBTRACT', 1.0, sq))
    comb = nt.nodes.new('ShaderNodeCombineColor')
    comb.location = (loc[0] + 200, loc[1])
    nt.links.new(sep.outputs[0], comb.inputs[0])
    nt.links.new(math_node(nt, 'SUBTRACT', 1.0, sep.outputs[1]), comb.inputs[1])
    nt.links.new(math_node(nt, 'MULTIPLY_ADD', z, 0.5, 0.5), comb.inputs[2])
    nm = nt.nodes.new('ShaderNodeNormalMap')
    nm.uv_map = uv_name
    nm.location = (loc[0] + 400, loc[1])
    nt.links.new(comb.outputs[0], nm.inputs['Color'])
    return nm.outputs[0]


def new_material(name):
    mat = bpy.data.materials.new(name)
    mat.use_nodes = True
    nt = mat.node_tree
    nt.nodes.clear()
    mat.use_backface_culling = False
    return mat, nt


def bark_material(lib, sid, bark, zone, tree_h):
    low, up, zone = bark
    mat, nt = new_material(f'bark_{sid}')
    out = nt.nodes.new('ShaderNodeOutputMaterial')
    bsdf = nt.nodes.new('ShaderNodeBsdfPrincipled')
    nt.links.new(bsdf.outputs[0], out.inputs[0])
    uvn = nt.nodes.new('ShaderNodeUVMap')
    uvn.uv_map = 'uv'

    def sample(name):
        tile = lib.bark_metres[name]
        mp = nt.nodes.new('ShaderNodeMapping')
        mp.inputs['Scale'].default_value = (1 / tile, 1 / tile, 1)
        nt.links.new(uvn.outputs[0], mp.inputs[0])
        res = []
        for suffix, colour in (('', True), ('_n', False), ('_rma', False)):
            img = lib.image(os.path.join(BARK_ROOT, 'master', f'{name}{suffix}.png'), colour)
            res.append(tex_node(nt, img, mp.outputs[0], (-800, 0)))
        return res

    lo = sample(low)
    col, nrm, rma = lo[0].outputs['Color'], lo[1].outputs['Color'], lo[2]
    rough = rma.outputs['Color']
    if up:
        hi = sample(up)
        attr = nt.nodes.new('ShaderNodeAttribute')
        attr.attribute_name = 'hz'
        a, b, mode = zone
        scale = tree_h if mode == 'share' else 1.0
        mr = nt.nodes.new('ShaderNodeMapRange')
        mr.interpolation_type = 'SMOOTHSTEP'
        mr.inputs[1].default_value = a * scale
        mr.inputs[2].default_value = b * scale
        nt.links.new(attr.outputs['Fac'], mr.inputs[0])
        fac = mr.outputs[0]
        col = mix_color(nt, fac, col, hi[0].outputs['Color'])
        nrm = mix_color(nt, fac, nrm, hi[1].outputs['Color'])
        rough = mix_color(nt, fac, rough, hi[2].outputs['Color'])
    sep = nt.nodes.new('ShaderNodeSeparateColor')
    nt.links.new(rough, sep.inputs[0])
    mul = nt.nodes.new('ShaderNodeMix')
    mul.data_type = 'RGBA'
    mul.blend_type = 'MULTIPLY'
    mul.inputs[0].default_value = 1.0
    nt.links.new(col, mul.inputs[6])
    comb = nt.nodes.new('ShaderNodeCombineColor')
    for i in range(3):
        nt.links.new(sep.outputs[2], comb.inputs[i])
    nt.links.new(comb.outputs[0], mul.inputs[7])
    nt.links.new(mul.outputs[2], bsdf.inputs['Base Color'])
    nt.links.new(sep.outputs[0], bsdf.inputs['Roughness'])
    nt.links.new(normal_from_map(nt, nrm, 'uv'), bsdf.inputs['Normal'])
    return mat


def leaf_material(lib, sid, stem):
    mat, nt = new_material(f'leaf_{sid}')
    mat.surface_render_method = 'DITHERED'
    out = nt.nodes.new('ShaderNodeOutputMaterial')
    uvn = nt.nodes.new('ShaderNodeUVMap')
    uvn.uv_map = 'uv'
    if stem is None:
        bsdf = nt.nodes.new('ShaderNodeBsdfPrincipled')
        bsdf.inputs['Base Color'].default_value = (0.12, 0.32, 0.07, 1.0)
        bsdf.inputs['Roughness'].default_value = 0.6
        nt.links.new(bsdf.outputs[0], out.inputs[0])
        return mat
    t_col = tex_node(nt, lib.image(stem + '.png', True), uvn.outputs[0], (-800, 300))
    t_nrm = tex_node(nt, lib.image(stem + '_n.png', False), uvn.outputs[0], (-800, 0))
    t_rma = tex_node(nt, lib.image(stem + '_rma.png', False), uvn.outputs[0], (-800, -300))
    t_tr = tex_node(nt, lib.image(stem + '_t.png', False), uvn.outputs[0], (-800, -600))
    bsdf = nt.nodes.new('ShaderNodeBsdfPrincipled')
    rma = nt.nodes.new('ShaderNodeSeparateColor')
    nt.links.new(t_rma.outputs['Color'], rma.inputs[0])
    ao = nt.nodes.new('ShaderNodeCombineColor')
    for i in range(3):
        nt.links.new(rma.outputs[2], ao.inputs[i])
    mul = nt.nodes.new('ShaderNodeMix')
    mul.data_type = 'RGBA'
    mul.blend_type = 'MULTIPLY'
    mul.inputs[0].default_value = 1.0
    nt.links.new(t_col.outputs['Color'], mul.inputs[6])
    nt.links.new(ao.outputs[0], mul.inputs[7])
    nt.links.new(mul.outputs[2], bsdf.inputs['Base Color'])
    nt.links.new(rma.outputs[0], bsdf.inputs['Roughness'])
    nt.links.new(normal_from_map(nt, t_nrm.outputs['Color'], 'uv'), bsdf.inputs['Normal'])
    # Light through the blade: a translucent share by the transmission map, then the coverage cuts the blade out.
    trans = nt.nodes.new('ShaderNodeBsdfTranslucent')
    nt.links.new(mul.outputs[2], trans.inputs['Color'])
    body = nt.nodes.new('ShaderNodeMixShader')
    tsep = nt.nodes.new('ShaderNodeSeparateColor')
    nt.links.new(t_tr.outputs['Color'], tsep.inputs[0])
    nt.links.new(math_node(nt, 'MULTIPLY', tsep.outputs[0], 0.6), body.inputs[0])
    nt.links.new(bsdf.outputs[0], body.inputs[1])
    nt.links.new(trans.outputs[0], body.inputs[2])
    clip = nt.nodes.new('ShaderNodeMixShader')
    nt.links.new(math_node(nt, 'GREATER_THAN', t_col.outputs['Alpha'], 0.5), clip.inputs[0])
    clear = nt.nodes.new('ShaderNodeBsdfTransparent')
    nt.links.new(clear.outputs[0], clip.inputs[1])
    nt.links.new(body.outputs[0], clip.inputs[2])
    nt.links.new(clip.outputs[0], out.inputs[0])
    return mat


# -- scene ------------------------------------------------------------------------------------------------------

def clear_scene():
    for coll in (bpy.data.objects, bpy.data.meshes, bpy.data.materials, bpy.data.cameras, bpy.data.lights):
        for item in list(coll):
            coll.remove(item)


def build(lib, dtgr, out, sid, which=None):
    axes, points, leaves = read_dtgr(dtgr)
    clear_scene()
    bpy.context.preferences.filepaths.use_relative_paths = False
    scene = bpy.context.scene
    tree_h = float(to_blender(points[:, :3])[:, 2].max())

    verts, normals, uvs, quads = build_wood(axes, points)
    mesh = make_mesh('wood', verts, quads, 'uv', uvs, {'hz': verts[:, 2]}, normals)
    wood = bpy.data.objects.new('wood', mesh)
    scene.collection.objects.link(wood)
    bark = lib.bark_set(sid)
    if bark:
        mesh.materials.append(bark_material(lib, sid, bark, bark[2], tree_h))
    else:
        mat, nt = new_material(f'bark_{sid}')
        nt.nodes.new('ShaderNodeOutputMaterial')
        bsdf = nt.nodes.new('ShaderNodeBsdfPrincipled')
        bsdf.inputs['Base Color'].default_value = (0.2, 0.14, 0.09, 1.0)
        nt.links.new(bsdf.outputs[0], nt.nodes['Material Output'].inputs[0])
        mesh.materials.append(mat)

    notes = []
    if len(leaves):
        lset = lib.card_set(sid)
        if lset and which:
            notes.append(f'{sid}: its leaves are branch cards, --layers {which} not drawn')
        if not lset:
            notes.append(f'{sid}: no branch card in its master set, its leaves drawn instead')
            lset = lib.leaf_set(sid, which or lib.leaves.get(sid, {}).get('layers'))
        if lset:
            stem, names = lset
            atlas = load_json(os.path.join(LEAF_ROOT, 'pbr', sid, 'atlas.json'))['cells']
            names = [n for n in names if n in atlas]
            cells, aspects = [atlas[n] for n in names], [lib.aspect.get(n) for n in names]
        else:
            stem, cells, aspects = None, [[0.0, 0.0, 1.0, 1.0]], [None]
            notes.append(f'{sid}: no master leaf set, plain green leaves')
        lv, luv = build_leaves(leaves, cells, aspects)
        lquads = np.arange(len(lv), dtype=np.int32).reshape(-1, 4)
        lmesh = make_mesh('leaves', lv, lquads, 'uv', luv)
        lmesh.materials.append(leaf_material(lib, sid, stem))
        lobj = bpy.data.objects.new('leaves', lmesh)
        scene.collection.objects.link(lobj)

    os.makedirs(os.path.dirname(os.path.abspath(out)), exist_ok=True)
    # (No .blend1 beside a scene written again.)
    bpy.context.preferences.filepaths.save_version = 0
    bpy.ops.wm.save_as_mainfile(filepath=out, relative_remap=False, compress=True)
    return notes


def species_of(variant, models):
    for sid, items in models.items():
        if any(m['name'] == variant for m in items):
            return sid
    return re.sub(r'_[a-z]\d+$', '', variant)


def main():
    argv = sys.argv[sys.argv.index('--') + 1:] if '--' in sys.argv else []
    ap = argparse.ArgumentParser(prog='dtgr_blend.py')
    ap.add_argument('files', nargs='*', help='<tree.dtgr> <out.blend>')
    ap.add_argument('--sid', help='the species when the file name does not say it')
    ap.add_argument('--layers', choices=('leaf', 'leaflet', 'whole'), help='the leaf layers the leaves draw where the species has no branch card')
    ap.add_argument('--all', nargs='?', const=DEFAULT_OUT, metavar='OUT_DIR',
                    help='every variant of grown.json into <out dir>\\<species>\\<variant>_game.blend')
    o = ap.parse_args(argv)
    lib = Library()
    models = load_json(GROWN_JSON)['models']
    t0 = time.time()
    if o.all:
        done = 0
        for sid, items in models.items():
            for m in items:
                src = os.path.join(TREES_SRC, m['name'] + '.dtgr')
                dst = os.path.join(o.all, sid, m['name'] + '_game.blend')
                for note in build(lib, src, dst, sid):
                    print(note)
                done += 1
                print(f'{done} {m["name"]} {time.time() - t0:.0f} s', flush=True)
        print(f'{done} blends in {time.time() - t0:.0f} s')
        return
    if len(o.files) != 2:
        ap.error('give <tree.dtgr> <out.blend> or --all')
    src, dst = o.files
    sid = o.sid or species_of(os.path.splitext(os.path.basename(src))[0], models)
    for note in build(lib, src, dst, sid, o.layers):
        print(note)
    print(f'{dst} in {time.time() - t0:.1f} s')


main()
