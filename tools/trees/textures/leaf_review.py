# Copyright (c) 2026 Grizzly
# Released under the MIT licence, see License.txt
"""The review sheets of the new trees' leaf layers (WORK/textures/leaf/review/<sid>.png): the species' master set
(leaf_layers.py) on a twig rendered in Blender (Cycles, headless), its upper side and its underside, beside the
photographs its layers were cut from at the same scale (a 10 cm bar on every sheet).

    python -I leaf_review.py <work dir> [--only pin_syl,que_rob] [--samples 24] [--px 760]

The script runs itself inside Blender (--background --factory-startup) for the renders, then composes the sheets.
"""
import json
import math
import os
import subprocess
import sys

sys.path.insert(0, os.path.join(os.path.dirname(os.path.abspath(__file__)), '..', '..'))
from places import find  # noqa: E402

BLENDER = str(find('blender'))
V0 = 0.016
ASPECT = 0.56  # the renders' height over their width


# ---------------------------------------------------------------------------------------------------------------------
# Inside Blender.

def blender_main(work, sids, samples, px):
    import bpy
    doc = json.load(open(os.path.join(work, 'layers.json'), encoding='utf-8'))
    recs = {r['name']: r for r in doc['layers']}
    out = os.path.join(work, 'build', 'review')
    os.makedirs(out, exist_ok=True)
    for sid in sids:
        sp = doc['species'].get(sid)
        if not sp or 'layers' not in sp:
            continue
        bpy.ops.wm.read_factory_settings(use_empty=True)
        sc = bpy.context.scene
        sc.render.engine = 'CYCLES'
        sc.cycles.device = 'CPU'
        sc.cycles.samples = samples
        sc.cycles.use_denoising = True
        sc.cycles.transparent_max_bounces = 64
        sc.render.film_transparent = True
        sc.render.resolution_x, sc.render.resolution_y = px, int(px * ASPECT)
        sc.render.image_settings.file_format = 'PNG'
        sc.render.image_settings.color_mode = 'RGBA'
        sc.view_settings.view_transform = 'Standard'
        world = bpy.data.worlds.new('w')
        nodes_on(world)
        world.node_tree.nodes['Background'].inputs['Color'].default_value = (0.55, 0.62, 0.72, 1.0)
        world.node_tree.nodes['Background'].inputs['Strength'].default_value = 0.55
        sc.world = world
        pdir = os.path.join(work, 'pbr', sid)
        atlas = json.load(open(os.path.join(pdir, 'atlas.json')))['cells']
        mat = leaf_material(bpy, sid, pdir, os.path.join(work, 'build', '%s_under.png' % sid))
        bark = bpy.data.materials.new('bark')
        bark.diffuse_color = (0.16, 0.12, 0.08, 1.0)
        nodes_on(bark)
        bark.node_tree.nodes['Principled BSDF'].inputs['Base Color'].default_value = (0.16, 0.12, 0.08, 1.0)
        kinds = sp['layers']
        names = kinds.get('needles') or kinds.get('leaf') or []
        root = bpy.data.objects.new('set', None)
        sc.collection.objects.link(root)
        ext = build_twig(bpy, sc, root, [recs[n] for n in names], atlas, mat, bark, sp)
        cam = bpy.data.cameras.new('cam')
        cam.type = 'ORTHO'
        cam.ortho_scale = max(ext['w'], ext['h'] / ASPECT) * 1.08
        co = bpy.data.objects.new('cam', cam)
        co.location = (ext['cx'], ext['cy'], 2.0)
        sc.collection.objects.link(co)
        sc.camera = co
        sun = bpy.data.lights.new('sun', 'SUN')
        sun.energy = 3.2
        so = bpy.data.objects.new('sun', sun)
        so.rotation_euler = (math.radians(35), math.radians(-20), 0.0)
        sc.collection.objects.link(so)
        for side, rot in (('up', 0.0), ('down', math.pi)):
            # (The underside: the whole twig turned over about its stem, under the same camera and sun.)
            root.rotation_euler = (rot, 0.0, 0.0)
            root.location = (0.0, 2.0 * ext['cy'] if rot else 0.0, 0.0)
            sc.render.filepath = os.path.join(out, '%s_%s.png' % (sid, side))
            bpy.ops.render.render(write_still=True)
        with open(os.path.join(out, '%s.json' % sid), 'w') as f:
            json.dump(dict(cm_per_px=max(ext['w'], ext['h'] / ASPECT) * 1.08 * 100.0 / px), f)
        print('[review] %s rendered' % sid, flush=True)


def nodes_on(idb):
    if idb.node_tree is None:
        idb.use_nodes = True


def leaf_material(bpy, sid, pdir, under_png):
    m = bpy.data.materials.new('leaf_' + sid)
    nodes_on(m)
    nt = m.node_tree
    N, L = nt.nodes, nt.links
    for n in list(N):
        N.remove(n)

    def img(path, colour):
        t = N.new('ShaderNodeTexImage')
        t.image = bpy.data.images.load(path)
        t.image.colorspace_settings.name = 'sRGB' if colour else 'Non-Color'
        t.interpolation = 'Cubic'
        return t
    base = img(os.path.join(pdir, sid + '_leaf.png'), True)
    under = img(under_png, True)
    nrm = img(os.path.join(pdir, sid + '_leaf_n.png'), False)
    rma = img(os.path.join(pdir, sid + '_leaf_rma.png'), False)
    tr = img(os.path.join(pdir, sid + '_leaf_t.png'), False)
    geo = N.new('ShaderNodeNewGeometry')
    mix_col = N.new('ShaderNodeMix')
    mix_col.data_type = 'RGBA'
    sock = lambda socks, name: [x for x in socks if x.name == name and x.enabled][0]  # noqa: E731
    L.new(geo.outputs['Backfacing'], sock(mix_col.inputs, 'Factor'))
    L.new(base.outputs['Color'], sock(mix_col.inputs, 'A'))
    L.new(under.outputs['Color'], sock(mix_col.inputs, 'B'))
    col_out = sock(mix_col.outputs, 'Result')
    # (TEXTURE_MAPS.md: G is Y along +V down the picture; Blender's tangent space has +V up the picture.)
    sep = N.new('ShaderNodeSeparateColor')
    L.new(nrm.outputs['Color'], sep.inputs['Color'])
    inv = N.new('ShaderNodeMath')
    inv.operation = 'SUBTRACT'
    inv.inputs[0].default_value = 1.0
    L.new(sep.outputs['Green'], inv.inputs[1])
    comb = N.new('ShaderNodeCombineColor')
    L.new(sep.outputs['Red'], comb.inputs['Red'])
    L.new(inv.outputs['Value'], comb.inputs['Green'])
    L.new(sep.outputs['Blue'], comb.inputs['Blue'])
    nmap = N.new('ShaderNodeNormalMap')
    L.new(comb.outputs['Color'], nmap.inputs['Color'])
    sep2 = N.new('ShaderNodeSeparateColor')
    L.new(rma.outputs['Color'], sep2.inputs['Color'])
    pb = N.new('ShaderNodeBsdfPrincipled')
    L.new(col_out, pb.inputs['Base Color'])
    L.new(sep2.outputs['Red'], pb.inputs['Roughness'])
    L.new(nmap.outputs['Normal'], pb.inputs['Normal'])
    tl = N.new('ShaderNodeBsdfTranslucent')
    L.new(col_out, tl.inputs['Color'])
    L.new(nmap.outputs['Normal'], tl.inputs['Normal'])
    mt = N.new('ShaderNodeMixShader')
    L.new(tr.outputs['Color'], mt.inputs['Fac'])
    L.new(pb.outputs['BSDF'], mt.inputs[1])
    L.new(tl.outputs['BSDF'], mt.inputs[2])
    tp = N.new('ShaderNodeBsdfTransparent')
    ma = N.new('ShaderNodeMixShader')
    L.new(base.outputs['Alpha'], ma.inputs['Fac'])
    L.new(tp.outputs['BSDF'], ma.inputs[1])
    L.new(mt.outputs['Shader'], ma.inputs[2])
    o = N.new('ShaderNodeOutputMaterial')
    L.new(ma.outputs['Shader'], o.inputs['Surface'])
    base.image.alpha_mode = 'CHANNEL_PACKED'
    return m


def leaf_quad(bpy, rec, cell, mat, at, d, z, parent, sc):
    """One layer's square as a quad: its petiole's end (v 0.016) at `at`, its midrib along d (x, y), the upper side
    up; the uvs its atlas cell's."""
    bl, bw = rec['box_mm'][0] / 1000.0, rec['box_mm'][1] / 1000.0
    ax, ay = d
    cx, cy = -ay, ax
    u0, v0, u1, v1 = cell
    verts, uvs = [], []
    for lu, lv in ((0, 0), (1, 0), (1, 1), (0, 1)):
        a = (lv - V0) * bl
        c = (lu - 0.5) * bw
        verts.append((at[0] + ax * a + cx * c, at[1] + ay * a + cy * c, z))
        uvs.append((u0 + lu * (u1 - u0), 1.0 - (v0 + lv * (v1 - v0))))
    me = bpy.data.meshes.new(rec['name'])
    me.from_pydata(verts, [], [(0, 1, 2, 3)])
    uv = me.uv_layers.new(name='UVMap')
    for li, loop in enumerate(me.loops):
        uv.data[li].uv = uvs[loop.vertex_index]
    me.materials.append(mat)
    ob = bpy.data.objects.new(rec['name'], me)
    ob.parent = parent
    sc.collection.objects.link(ob)
    return verts


def build_twig(bpy, sc, root, recs, atlas, mat, bark, sp):
    """A straight twig across the picture, its tip to the right, with the layers alternating along it at 50 degrees
    (35 for needle tufts), the species' layers in turn; returns the set's middle and extents (m)."""
    n = 8 if len(recs) <= 4 else 2 * len(recs)
    if sp.get('leaf_kind') in ('compound', 'palmate'):
        n = 4
    if sp.get('leaf_kind') == 'needles':
        n = 6
    step = 0.55 * max(r['length_cm'] for r in recs) / 100.0
    if sp.get('leaf_kind') == 'needles':
        step = 0.45 * max(r['length_cm'] for r in recs) / 100.0
    stem = step * (n + 1)
    pts = []
    for i in range(n):
        x = step * (i + 0.6)
        sg = 1.0 if i % 2 == 0 else -1.0
        ang = math.radians(50.0 if sp.get('leaf_kind') != 'needles' else 35.0)
        d = (math.cos(ang), sg * math.sin(ang))
        r = recs[i % len(recs)]
        pts += leaf_quad(bpy, r, atlas[r['name']], mat, (x, 0.0), d, 0.002 * (i % 3), root, sc)
    bpy.ops.mesh.primitive_cylinder_add(radius=0.0025, depth=stem, location=(stem / 2.0, 0.0, -0.002))
    cyl = bpy.context.active_object
    cyl.rotation_euler = (0.0, math.radians(90), 0.0)
    cyl.data.materials.append(bark)
    cyl.parent = root
    xs = [p[0] for p in pts] + [0.0, stem]
    ys = [p[1] for p in pts] + [0.0]
    cx, cy = 0.5 * (min(xs) + max(xs)), 0.5 * (min(ys) + max(ys))
    return dict(cx=cx, cy=cy, w=max(xs) - min(xs), h=max(ys) - min(ys))


# ---------------------------------------------------------------------------------------------------------------------
# The sheets.

def compose(work, sids):
    from PIL import Image, ImageDraw
    doc = json.load(open(os.path.join(work, 'layers.json'), encoding='utf-8'))
    recs = {r['name']: r for r in doc['layers']}
    rdir = os.path.join(work, 'build', 'review')
    odir = os.path.join(work, 'review')
    os.makedirs(odir, exist_ok=True)
    bg = (58, 58, 58)
    for sid in sids:
        sp = doc['species'].get(sid)
        meta = os.path.join(rdir, '%s.json' % sid)
        if not sp or not os.path.exists(meta):
            continue
        cmpp = json.load(open(meta))['cm_per_px']
        up = Image.open(os.path.join(rdir, '%s_up.png' % sid)).convert('RGBA')
        dn = Image.open(os.path.join(rdir, '%s_down.png' % sid)).convert('RGBA')
        W = up.width + 20
        # The photographs at the renders' scale: each source cut un-stretched to its real length and width.
        tiles = []
        for ref in sp.get('refs', []):
            w = max(int(ref['width_cm'] / cmpp), 8)
            h = max(int(ref['length_cm'] / cmpp), 8)
            for suffix in ('_ref', '_ref_under'):
                p = os.path.join(work, 'build', ref['name'] + suffix + '.png')
                if os.path.exists(p):
                    tiles.append((Image.open(p).convert('RGBA').resize((w, h), Image.LANCZOS),
                                  ref['name'].replace(sid + '_', '') + ('' if suffix == '_ref' else ' under')))
        rows, x, y, rh = [], 10, 0, 0
        for im, label in tiles:
            if x + im.width > W - 10 and x > 10:
                y += rh + 22
                x, rh = 10, 0
            rows.append((im, label, x, y))
            x += im.width + 12
            rh = max(rh, im.height)
        strip_h = (y + rh + 30) if tiles else 0
        head = 64
        y_dn = head + up.height + 18
        sheet = Image.new('RGB', (W, y_dn + dn.height + strip_h + 10), bg)
        sheet.paste(up, (10, head), up)
        sheet.paste(dn, (10, y_dn), dn)
        dr = ImageDraw.Draw(sheet)
        lay = ', '.join('%s %s' % (k, len(v)) for k, v in sp['layers'].items())
        dr.text((10, 6), '%s  %s  (%s)   layers: %s' % (sid, sp['latin'], sp.get('leaf_kind'), lay), fill=(255, 255, 255))
        src = '; '.join(sorted({(s.get('title') or s.get('atlas') or '')[:60] + ' [' + (s.get('licence') or '')[:16] + ']'
                                for n in sum(sp['layers'].values(), []) for s in recs[n]['sources']}))
        dr.text((10, 22), ('source: ' + src)[:230], fill=(200, 200, 200))
        if sp.get('proxy'):
            dr.text((10, 38), 'proxy: ' + sp['proxy'], fill=(255, 200, 120))
        dr.text((10, head - 12), 'upper side (twig from above)', fill=(220, 220, 220))
        dr.text((10, y_dn - 12), 'underside (twig turned over about its stem)', fill=(220, 220, 220))
        bar = int(10.0 / cmpp)
        y0 = head + up.height - 14
        dr.rectangle([W - 70 - bar, y0, W - 70, y0 + 4], fill=(255, 255, 255))
        dr.text((W - 64, y0 - 6), '10 cm', fill=(255, 255, 255))
        top = y_dn + dn.height + 18
        if tiles:
            dr.text((10, top - 14), 'the photographs the layers were cut from, same scale', fill=(220, 220, 220))
        for im, label, x, y in rows:
            sheet.paste(im, (x, top + y + 12), im)
            dr.text((x, top + y), label, fill=(230, 230, 160))
        tmp = os.path.join(odir, sid + '.tmp.png')
        sheet.save(tmp)
        os.replace(tmp, os.path.join(odir, sid + '.png'))
        print('sheet %s' % sid, flush=True)


def main():
    if '--' in sys.argv:
        a = sys.argv[sys.argv.index('--') + 1:]
        blender_main(a[0], a[1].split(','), int(a[2]), int(a[3]))
        return
    import argparse
    ap = argparse.ArgumentParser()
    ap.add_argument('work')
    ap.add_argument('--only')
    ap.add_argument('--samples', type=int, default=24)
    ap.add_argument('--px', type=int, default=1100)
    ap.add_argument('--sheets-only', action='store_true')
    o = ap.parse_args()
    doc = json.load(open(os.path.join(o.work, 'layers.json'), encoding='utf-8'))
    sids = [s for s in doc['species'] if 'layers' in doc['species'][s]]
    if o.only:
        sids = [s for s in sids if s in o.only.split(',')]
    if not o.sheets_only:
        r = subprocess.run([BLENDER, '--background', '--factory-startup', '--python', os.path.abspath(__file__), '--',
                            o.work, ','.join(sids), str(o.samples), str(o.px)], capture_output=True, text=True,
                           timeout=7200)
        for line in (r.stdout + r.stderr).splitlines():
            if line.startswith('[review]') or 'Error' in line or 'Traceback' in line:
                print(line)
    compose(o.work, sids)


if __name__ == '__main__':
    main()
