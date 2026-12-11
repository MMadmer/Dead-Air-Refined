"""Grows one variant of a species' recipe in The Grove 11 and exports its branches, its twig instances and the twig
meshes (docs/dead-air/TREES.md, "Grown trees and the generator").

    blender --background --factory-startup --python export_grove.py -- <add-on folder> <recipe.json> <variant> <out folder>
        [--twigs <twigs folder>] [--threads <n>] [--no-accel]

The recipe (tools/trees/grove/recipes/<species>.json) names The Grove's preset, the twig, the properties set over
the preset's, and its variants, each with its height, its growth limit in years, its random seed and properties of
its own over the recipe's; `crown_base` (of the recipe or a variant) is the share of the tree's height under which it
sheds its branches as it grows (self_prune). Writes <out>/<variant>_raw.json (read by the converter, convert/) and <out>/<variant>.blend (the
grown tree built with its twigs, for the previews).
"""
import os, sys, time, json, random, bpy, addon_utils
args = sys.argv[sys.argv.index("--") + 1:]
ADDON, RECIPE, VARIANT, OUT = args[0], args[1], args[2], args[3]
TWIGS = args[args.index("--twigs") + 1] if "--twigs" in args else r"D:\Programs\The Grove - Twigs"
recipe = json.load(open(RECIPE, encoding="utf-8"))
variant = [v for v in recipe["variants"] if v["name"] == VARIANT][0]
sys.path.insert(0, ADDON)
addon_utils.enable("TheGrove11", default_set=True, handle_error=lambda e: (_ for _ in ()).throw(e))
prefs = bpy.context.preferences.addons["TheGrove11"].preferences
prefs.twigs_path = TWIGS
prefs.textures_path = TWIGS + r"\TheGroveBarkTexturesPartA"
prefs.use_geometry_nodes = True
# The shade on every core (grove_accel.py); --no-accel grows with the add-on's own code, for a comparison.
if "--no-accel" not in args:
    sys.path.insert(0, os.path.dirname(os.path.abspath(__file__)))
    import grove_accel
    grove_accel.install(int(args[args.index("--threads") + 1]) if "--threads" in args else 0)
for o in list(bpy.data.objects):
    bpy.data.objects.remove(o)
# The seed goes in before the add operator, which already draws from random (the first branch's phyllotaxis), so a
# variant grows the same tree every time. The grove's file id is the process's: the add operator names it by the
# clock in hundredths of a second, and processes started together shared one file.
seed = int(variant.get("seed", 1))
random.seed(seed)
try:
    import numpy
    numpy.random.seed(seed)
except ImportError:
    pass
import TheGrove11.Operators.OperatorAdd as OA
OA.time = lambda: os.getpid() / 100.0
bpy.ops.the_grove.the_grove_11_add()
props = bpy.context.collection.THEGROVE11_Properties
props.presets_menu = recipe["preset"]
from TheGrove11.Twigs import list_twigs
twig = [t[0] for t in list_twigs(bpy.context) if recipe["twig"] in t[0]][0]
props.twig_menu = twig
# The recipe's properties over the preset's, then the variant's own over those.
for key, value in list(recipe.get("params", {}).items()) + list(variant.get("params", {}).items()):
    if not hasattr(props, key):
        raise SystemExit(f"[ex] unknown property {key}")
    setattr(props, key, value)
TARGET_H, MAX_YEARS = float(variant["height"]), int(variant.get("max_years", 150))
print(f"[ex] {VARIANT}: preset {props.presets_menu}, twig {twig}, seed {seed}, years per step {props.simulation_flushes}, "
      f"scale {props.simulation_scale}")
import TheGrove11.Operators.OperatorGrow as G
ctx = bpy.context
years, t0 = 0, time.time()
grove = G.load_grove(props.unique_id)
# The crown's self-pruning (`crown_base` of the variant or the recipe): each year the branches that leave below that
# share of the tree's height go - a share that grows with the tree to its full value at CROWN_BASE_FULL m, a sapling
# keeping its low shoots -, unless a branch is a leader (half the trunk's thickness at its foot, or its tip over its
# parent's), and a branch that bends down below that height is cut back where it does (The Grove's own low pruning,
# Branch.auto_prune_low). A stand's trees shed their shaded low limbs so; grown alone in the add-on's open field they
# kept them, and their long low limbs swept the ground.
CROWN_BASE = float(variant.get("crown_base", recipe.get("crown_base", 0.0)))
CROWN_BASE_FULL = 8.0


def self_prune():
    for tree in grove:
        base = tree.nodes[0].pos.z
        h = (tree.find_highest_point(base) - base) * props.simulation_scale
        share = CROWN_BASE * min(1.0, h / CROWN_BASE_FULL)
        if share > 0.0:
            tree.auto_prune_low(base + share * h / props.simulation_scale, tree.nodes[0].radius)


failures = 0
while years < MAX_YEARS:
    # The add-on's turn to the light fails on a shoot that grows straight against it (Vector.slerp of opposite vectors):
    # the rest of that year's growth is lost, the next year goes on.
    try:
        G.simulate(grove, props, flushes=props.simulation_flushes)
    except ValueError as e:
        failures += 1
        print(f"[ex] year {years + props.simulation_flushes}: {e}", flush=True)
        if failures > 3:
            raise
    years += props.simulation_flushes
    self_prune()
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

# The twig instances the geometry nodes made, and the meshes they instance (local space), with the pictures their
# materials wear.
dg = ctx.evaluated_depsgraph_get()
inst, twig_names = [], set()
for i in dg.object_instances:
    if i.is_instance and i.object.type == 'MESH':
        twig_names.add(i.object.original.name)
        inst.append(dict(o=i.object.original.name, m=[list(r) for r in i.matrix_world]))
meshes = {}
for name in twig_names:
    ob = bpy.data.objects[name]
    me = ob.data
    me.calc_loop_triangles()
    uv = me.uv_layers.active.data
    images = {}
    for m in me.materials:
        if m and m.use_nodes:
            images[m.name] = sorted({bpy.path.abspath(n.image.filepath) for n in m.node_tree.nodes
                                     if n.type == 'TEX_IMAGE' and n.image})
    meshes[name] = dict(v=[list(v.co) for v in me.vertices],
                        tris=[[list(t.vertices), [list(uv[l].uv) for l in t.loops], t.material_index, t.polygon_index]
                              for t in me.loop_triangles],
                        mats=[m.name if m else "" for m in me.materials], images=images)
tree_obj = [o for o in bpy.data.objects if o.type == 'MESH' and o.name not in twig_names and len(o.data.vertices) > 1000][0]
bb = [tree_obj.matrix_world @ __import__("mathutils").Vector(c) for c in tree_obj.bound_box]
info = dict(species=recipe["species"], variant=VARIANT, seed=seed, years=years, height=props['height'] * scale,
            scale=scale, preset=props.presets_menu, twig=twig,
            mesh_box=[[min(v[k] for v in bb) for k in range(3)], [max(v[k] for v in bb) for k in range(3)]],
            mesh_verts=len(tree_obj.data.vertices), mesh_faces=len(tree_obj.data.polygons))
json.dump(dict(info=info, branches=branches, instances=inst, meshes=meshes), open(OUT + "/" + VARIANT + "_raw.json", "w"))
nodes = sum(len(b['p']) for b in branches)
print(f"[ex] done: {years} years, height {info['height']:.2f} m, {len(branches)} branches, {nodes} nodes, "
      f"{len(inst)} twig instances of {sorted(twig_names)}, mesh box {info['mesh_box']}, {time.time() - t0:.0f} s")
bpy.ops.wm.save_as_mainfile(filepath=OUT + "/" + VARIANT + ".blend")
# The simulation's own file is scratch: a variant grows again from its recipe and seed.
import TheGrove11.File as GF
scratch = GF.get_grove_path(props.unique_id)
if scratch and os.path.isfile(scratch):
    os.remove(scratch)
