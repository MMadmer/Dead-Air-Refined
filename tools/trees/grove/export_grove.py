"""Grows a tree of The Grove 11 to a height and exports its branches, its twig instances and the twig meshes.

    blender --background --factory-startup --python export_grove.py -- <add-on folder> <out folder> <height m>
        <max years> [<preset> [<twig> [<twigs folder>]]]

Writes <out>/<name>_raw.json (read by grove_convert.py) and <out>/<name>.blend, where <name> is grove_<preset>.
The defaults: the Oak preset with the European oak twig from D:\\Programs\\The Grove - Twigs.
"""
import sys, time, json, bpy, addon_utils
args = sys.argv[sys.argv.index("--") + 1:]
ADDON, OUT, TARGET_H, MAX_YEARS = args[0], args[1], float(args[2]), int(args[3])
PRESET = args[4] if len(args) > 4 else "Oak"
TWIG = args[5] if len(args) > 5 else "OakEuropeanTwig"
TWIGS = args[6] if len(args) > 6 else r"D:\Programs\The Grove - Twigs"
NAME = "grove_" + PRESET.lower().replace(" ", "_")
sys.path.insert(0, ADDON)
addon_utils.enable("TheGrove11", default_set=True, handle_error=lambda e: (_ for _ in ()).throw(e))
prefs = bpy.context.preferences.addons["TheGrove11"].preferences
prefs.twigs_path = TWIGS
prefs.textures_path = TWIGS + r"\TheGroveBarkTexturesPartA"
prefs.use_geometry_nodes = True
for o in list(bpy.data.objects):
    bpy.data.objects.remove(o)
bpy.ops.the_grove.the_grove_11_add()
props = bpy.context.collection.THEGROVE11_Properties
props.presets_menu = PRESET
from TheGrove11.Twigs import list_twigs
twig = [t[0] for t in list_twigs(bpy.context) if TWIG in t[0]][0]
props.twig_menu = twig
print(f"[ex] preset {props.presets_menu}, twig {twig}, years per step {props.simulation_flushes}, scale {props.simulation_scale}")
import TheGrove11.Operators.OperatorGrow as G
ctx = bpy.context
years, t0 = 0, time.time()
grove = G.load_grove(props.unique_id)
while years < MAX_YEARS:
    G.simulate(grove, props, flushes=props.simulation_flushes)
    years += props.simulation_flushes
    h = grove[0].find_highest_point(0.0) * props.simulation_scale
    print(f"[ex] {years} years: height {h:.2f} m, {time.time() - t0:.0f} s", flush=True)
    if h >= TARGET_H:
        break
props['height'] = grove[0].find_highest_point(0.0)
G.save_grove(grove, props, ctx)
G.build(ctx, props, grove, ctx.collection, rebuild=True)
scale = props.simulation_scale

# The branches: every branch's nodes (world metres, Blender axes) and radii, its parent and the parent's node it leaves.
branches = []
def walk(br, parent, node_index):
    me = len(branches)
    branches.append(dict(parent=parent, node=node_index, trunk=bool(br.is_trunk), dead=bool(br.dead),
                         p=[[c * scale for c in n.pos] for n in br.nodes], r=[n.radius * scale for n in br.nodes],
                         ndead=[bool(n.dead) for n in br.nodes]))
    for i, n in enumerate(br.nodes):
        for sb in n.sub_branches:
            walk(sb, me, i)
for tree in grove:
    walk(tree, -1, 0)

# The twig instances the geometry nodes made, and the meshes they instance (local space).
dg = ctx.evaluated_depsgraph_get()
inst, twig_names = [], set()
for i in dg.object_instances:
    if i.is_instance and i.object.type == 'MESH':
        twig_names.add(i.object.original.name)
        inst.append(dict(o=i.object.original.name, m=[list(r) for r in i.matrix_world]))
meshes = {}
for name in twig_names:
    me = bpy.data.objects[name].data
    me.calc_loop_triangles()
    uv = me.uv_layers.active.data
    meshes[name] = dict(v=[list(v.co) for v in me.vertices],
                        tris=[[list(t.vertices), [list(uv[l].uv) for l in t.loops], t.material_index, t.polygon_index] for t in me.loop_triangles],
                        mats=[m.name if m else "" for m in me.materials])
tree_obj = [o for o in bpy.data.objects if o.type == 'MESH' and o.name not in twig_names and len(o.data.vertices) > 1000][0]
bb = [tree_obj.matrix_world @ __import__("mathutils").Vector(c) for c in tree_obj.bound_box]
info = dict(years=years, height=props['height'] * scale, scale=scale, preset=props.presets_menu, twig=twig,
            mesh_box=[[min(v[k] for v in bb) for k in range(3)], [max(v[k] for v in bb) for k in range(3)]],
            mesh_verts=len(tree_obj.data.vertices), mesh_faces=len(tree_obj.data.polygons))
json.dump(dict(info=info, branches=branches, instances=inst, meshes=meshes), open(OUT + "/" + NAME + "_raw.json", "w"))
nodes = sum(len(b['p']) for b in branches)
print(f"[ex] done: {years} years, height {info['height']:.2f} m, {len(branches)} branches, {nodes} nodes, "
      f"{len(inst)} twig instances of {sorted(twig_names)}, mesh box {info['mesh_box']}, {time.time() - t0:.0f} s")
bpy.ops.wm.save_as_mainfile(filepath=OUT + "/" + NAME + ".blend")
