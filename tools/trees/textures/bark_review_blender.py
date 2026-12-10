# Copyright (c) 2026 Grizzly
# Released under the MIT licence, see License.txt
"""Blender side of bark_review.py: cylinders wearing a bark's master set, rendered with Cycles.

    blender --background --factory-startup --python bark_review_blender.py -- <job.json>

job.json: {"samples": n, "size": px, "threads": n, "renders": [{"out", "basecolor", "rma", "metres", "diameter",
"depth_mm", "light": "sun" | "overcast"}]}. A cylinder of the given diameter (m), seen square from the side by an
orthographic camera whose frame is 1.4 diameters wide (so a render's pixels per millimetre are known), the bark
wrapped a whole number of tiles round it (at least one) and square tiles along it, as the engine wraps it; the
relief displaced from the height (rma A over depth_mm, with bump below the mesh's resolution), roughness from rma R,
the colour from the base colour. Up the trunk is row 0 of the pictures, so v runs down the cylinder.
"""
import json
import math
import os
import sys

import bpy
import numpy as np

AROUND = 1024
ALONG = 640


def cylinder(name):
    """A unit-diameter cylinder 2.0 long (z from -1 to 1), quads, smooth; uv set per render."""
    me = bpy.data.meshes.new(name)
    a = np.linspace(0.0, 2.0 * math.pi, AROUND + 1)
    z = np.linspace(-1.0, 1.0, ALONG + 1)
    A, Z = np.meshgrid(a, z)
    verts = np.stack([0.5 * np.cos(A), 0.5 * np.sin(A), Z], -1).reshape(-1, 3)
    w = AROUND + 1
    i = np.arange(ALONG)[:, None] * w + np.arange(AROUND)[None, :]
    quads = np.stack([i, i + 1, i + 1 + w, i + w], -1).reshape(-1, 4)
    me.vertices.add(len(verts))
    me.vertices.foreach_set('co', verts.astype(np.float32).ravel())
    me.loops.add(quads.size)
    me.loops.foreach_set('vertex_index', quads.astype(np.int32).ravel())
    me.polygons.add(len(quads))
    me.polygons.foreach_set('loop_start', (np.arange(len(quads)) * 4).astype(np.int32))
    me.polygons.foreach_set('use_smooth', np.ones(len(quads), bool))
    me.update(calc_edges=True)
    me.uv_layers.new(name='UVMap')
    ob = bpy.data.objects.new(name, me)
    # The displaced relief shadows itself in blotches along the low sun's terminator without these offsets.
    ob.shadow_terminator_geometry_offset = 0.5
    ob.shadow_terminator_shading_offset = 0.2
    bpy.context.scene.collection.objects.link(ob)
    return ob, A.ravel(), Z.ravel(), quads


def set_uv(ob, A, Z, quads, diameter, metres):
    tiles = max(1, round(math.pi * diameter / metres))
    # u: a whole number of tiles round; v: square tiles along, decreasing up the trunk (row 0 = the lower end).
    tile_len = math.pi * diameter / tiles
    u = A / (2.0 * math.pi) * tiles
    v = 1.0 - (Z * diameter) / tile_len
    uv = np.stack([u, v], -1)[quads.ravel()]
    ob.data.uv_layers['UVMap'].data.foreach_set('uv', uv.astype(np.float32).ravel())
    return tiles


def material():
    m = bpy.data.materials.new('bark')
    m.use_nodes = True
    nt = m.node_tree
    for n in list(nt.nodes):
        nt.nodes.remove(n)
    out = nt.nodes.new('ShaderNodeOutputMaterial')
    bsdf = nt.nodes.new('ShaderNodeBsdfPrincipled')
    bc = nt.nodes.new('ShaderNodeTexImage')
    bc.name = 'basecolor'
    rma = nt.nodes.new('ShaderNodeTexImage')
    rma.name = 'rma'
    sep = nt.nodes.new('ShaderNodeSeparateColor')
    disp = nt.nodes.new('ShaderNodeDisplacement')
    disp.name = 'disp'
    disp.inputs['Midlevel'].default_value = 0.5
    nt.links.new(bc.outputs['Color'], bsdf.inputs['Base Color'])
    nt.links.new(rma.outputs['Color'], sep.inputs['Color'])
    nt.links.new(sep.outputs['Red'], bsdf.inputs['Roughness'])
    nt.links.new(rma.outputs['Alpha'], disp.inputs['Height'])
    nt.links.new(bsdf.outputs['BSDF'], out.inputs['Surface'])
    nt.links.new(disp.outputs['Displacement'], out.inputs['Displacement'])
    bsdf.inputs['Specular IOR Level'].default_value = 0.5
    try:
        m.displacement_method = 'BOTH'
    except AttributeError:
        m.cycles.displacement_method = 'BOTH'
    return m


def image(path, colour):
    im = bpy.data.images.load(path, check_existing=True)
    im.colorspace_settings.name = 'sRGB' if colour else 'Non-Color'
    im.alpha_mode = 'CHANNEL_PACKED'
    return im


def main():
    job = json.load(open(sys.argv[sys.argv.index('--') + 1], encoding='utf-8'))
    sc = bpy.context.scene
    for ob in list(bpy.data.objects):
        bpy.data.objects.remove(ob)
    sc.render.engine = 'CYCLES'
    sc.cycles.device = 'CPU'
    sc.cycles.samples = job.get('samples', 32)
    sc.cycles.use_denoising = True
    sc.render.threads_mode = 'FIXED'
    sc.render.threads = job.get('threads', 6)
    sc.render.resolution_x = sc.render.resolution_y = job.get('size', 480)
    sc.render.resolution_percentage = 100
    sc.render.film_transparent = False
    sc.view_settings.view_transform = 'Standard'
    sc.view_settings.look = 'None'
    sc.render.image_settings.file_format = 'PNG'
    world = bpy.data.worlds.new('w')
    sc.world = world
    world.use_nodes = True
    bg = world.node_tree.nodes['Background']
    cam_data = bpy.data.cameras.new('cam')
    cam_data.type = 'ORTHO'
    cam = bpy.data.objects.new('cam', cam_data)
    sc.collection.objects.link(cam)
    sc.camera = cam
    cam.location = (0.0, -5.0, 0.0)
    cam.rotation_euler = (math.pi / 2, 0.0, 0.0)
    sun_data = bpy.data.lights.new('sun', 'SUN')
    sun = bpy.data.objects.new('sun', sun_data)
    sc.collection.objects.link(sun)
    ob, A, Z, quads = cylinder('stem')
    mat = material()
    ob.data.materials.append(mat)
    nt = mat.node_tree
    for r in job['renders']:
        d = r['diameter']
        ob.scale = (d, d, d)
        cam_data.ortho_scale = 1.4 * d
        cam_data.clip_end = 20.0
        tiles = set_uv(ob, A, Z, quads, d, r['metres'])
        nt.nodes['basecolor'].image = image(r['basecolor'], True)
        nt.nodes['rma'].image = image(r['rma'], False)
        # The relief in metres over the cylinder's scale (the object is scaled by its diameter).
        # Whole tiles round the stem scale the bark, its relief with it.
        shrink = math.pi * d / tiles / r['metres']
        nt.nodes['disp'].inputs['Scale'].default_value = r['depth_mm'] * shrink / 1000.0 / d
        if r['light'] == 'sun':
            # A low sun from the left and a little behind: it grazes the furrows across the stem.
            sun_data.energy = 4.5
            sun_data.angle = math.radians(0.6)
            sun.rotation_euler = (math.radians(90 - 14), 0.0, math.radians(-62))
            sun.hide_render = False
            bg.inputs['Color'].default_value = (0.55, 0.62, 0.75, 1.0)
            bg.inputs['Strength'].default_value = 0.12
        else:
            sun.hide_render = True
            bg.inputs['Color'].default_value = (0.85, 0.85, 0.85, 1.0)
            bg.inputs['Strength'].default_value = 1.0
        # Written through a temp name: a render cut off leaves no half picture under the real one.
        tmp = r['out'][:-4] + '.tmp.png'
        sc.render.filepath = tmp
        bpy.ops.render.render(write_still=True)
        os.replace(tmp, r['out'])
        print('rendered', r['out'], 'tiles round', tiles, flush=True)


main()
