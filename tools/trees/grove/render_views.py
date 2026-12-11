# Copyright (c) 2026 Grizzly
# Released under the MIT licence, see License.txt
"""The previews of one grown variant, to hold against its species' photographs (grow.py --previews).

    blender -b <variant.blend> --python render_views.py -- <out prefix> [<tile w> <tile h>]

Writes <prefix>_side.png (leaves, from 1.7 m high, twice the height away), _bare.png (the same without twigs), _up.png
(from under the crown looking up), _trunk.png (the lower 3 m), _joints.png (where the limbs leave the trunk, no
twigs) and _views.json (the height, the crown's base and radius, the trunk's radius at 1.3 m, the twigs)."""
import bpy, sys, math, json
from mathutils import Vector
a = sys.argv[sys.argv.index("--") + 1:]
OUT = a[0]
TW, TH = (int(a[1]), int(a[2])) if len(a) > 2 else (450, 600)
sc = bpy.context.scene
tree = [o for o in sc.objects if o.type == 'MESH' and o.modifiers.get("Twigs")][0]
dg = bpy.context.evaluated_depsgraph_get()
tw = [i.matrix_world.translation.copy() for i in dg.object_instances if i.is_instance]
me = tree.evaluated_get(dg).data
H = max(v.co.z for v in me.vertices)
zs = sorted(p.z for p in tw) or [H * 0.5]
crown_base = zs[int(len(zs) * 0.03)]
rads = sorted(math.hypot(p.x, p.y) for p in tw) or [H * 0.2]
crown_r = rads[int(len(rads) * 0.95)]
raw = json.load(open(bpy.data.filepath[:-6] + "_raw.json"))
trunk = [b for b in raw["branches"] if b["parent"] < 0][0]
k = min(range(len(trunk["p"])), key=lambda i: abs(trunk["p"][i][2] - 1.3))
r0, tx, ty = trunk["r"][k], trunk["p"][k][0], trunk["p"][k][1]


def trunk_at(z):
    j = min(range(len(trunk["p"])), key=lambda i: abs(trunk["p"][i][2] - z))
    return trunk["p"][j][0], trunk["p"][j][1]
# The scene: a sky, a sun, a ground.
w = sc.world or bpy.data.worlds.new("W"); sc.world = w
bg = w.node_tree.nodes.get("Background"); bg.inputs[0].default_value = (0.55, 0.65, 0.8, 1); bg.inputs[1].default_value = 0.9
sun = bpy.data.objects.new("Sun", bpy.data.lights.new("Sun", 'SUN')); sc.collection.objects.link(sun)
sun.data.energy = 3.5; sun.data.angle = math.radians(3); sun.rotation_euler = (math.radians(40), 0, math.radians(35))
bpy.ops.mesh.primitive_plane_add(size=400); g = bpy.context.active_object
gm = bpy.data.materials.new("Ground")
gm.node_tree.nodes["Principled BSDF"].inputs[0].default_value = (0.18, 0.2, 0.13, 1); g.data.materials.append(gm)
r = sc.render; r.engine = 'BLENDER_EEVEE'; r.resolution_x, r.resolution_y = TW, TH; r.film_transparent = False
sc.eevee.taa_render_samples = 16
try:
    sc.view_settings.view_transform = 'AgX'
except Exception:
    pass
cam = bpy.data.objects.new("Cam", bpy.data.cameras.new("Cam")); sc.collection.objects.link(cam); sc.camera = cam
cam.data.sensor_fit = 'VERTICAL'; cam.data.clip_start = 0.05; cam.data.clip_end = 1000


def shot(name, pos, target, fov_deg, twigs=True):
    cam.location = Vector(pos)
    d = Vector(target) - Vector(pos)
    cam.rotation_euler = d.to_track_quat('-Z', 'Y').to_euler()
    cam.data.angle = math.radians(fov_deg)
    tree.modifiers["Twigs"].show_render = twigs
    r.filepath = f"{OUT}_{name}.png"
    bpy.ops.render.render(write_still=True)


D = 2.0 * H
lo, hi = math.atan2(-1.7, D), math.atan2(H - 1.7, D)
mid = (lo + hi) / 2
tgt = (0, 0, 1.7 + D * math.tan(mid))
fov = math.degrees(hi - lo) * 1.12
fov = max(fov, math.degrees(2 * math.atan(crown_r * 1.15 / D) * TH / TW))
shot("side", (0, -D, 1.7), tgt, fov)
shot("bare", (0, -D, 1.7), tgt, fov, twigs=False)
z0 = max(1.7, crown_base - 3.0)
ux, uy = trunk_at(crown_base + (H - crown_base) * 0.45)
shot("up", (tx + min(crown_r * 0.35, 2.5), ty - min(crown_r * 0.2, 1.5), z0), (ux, uy, crown_base + (H - crown_base) * 0.45), 80)
dt = r0 + 2.2
shot("trunk", (tx + 0.4, ty - dt, 1.5), (tx, ty, 1.45), math.degrees(2 * math.atan(1.7 / dt)))
dj = max(3.0, min(crown_r * 0.7, 7.0))
jz = max(crown_base, 2.0)
jx, jy = trunk_at(jz + dj * 0.3)
shot("joints", (jx + dj * 0.3, jy - dj, jz), (jx, jy, jz + dj * 0.3), 55, twigs=False)
json.dump(dict(H=H, crown_base=crown_base, crown_r=crown_r, r0=r0, twigs=len(tw)), open(OUT + "_views.json", "w"))
print("[rv] done", OUT, round(H, 2), round(crown_base, 2), round(crown_r, 2), round(r0, 3), len(tw))
