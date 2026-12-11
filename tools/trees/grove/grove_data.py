"""What the native grower (accel/grove_grow.cpp) takes from The Grove 11 add-on, read once in Blender:

- <work>/grove/data/props.json: every property of the add-on's grove settings with its type and default, the presets'
  folder, the properties the add operator plants a tree with (its defaults under the "Ash" preset), and the
  properties as the add-on resolves them for every variant of every recipe (those, the recipe's preset, the recipe's
  and the variant's properties) - grow.py resolves them itself, and grow.py --check-props holds the two to each other;
- <work>/grove/data/twigs/<twig>.json: per twig file the objects the add-on gives the end, side, upward and dead
  twigs, and their meshes as export_grove.py writes them.

    blender --background --factory-startup --python grove_data.py -- <add-on folder> <recipes folder> <out folder>
        [--twigs <twigs folder>]
"""
import json
import os
import sys

import addon_utils
import bpy

args = sys.argv[sys.argv.index("--") + 1:]
ADDON, RECIPES, OUT = args[0], args[1], args[2]
TWIGS = args[args.index("--twigs") + 1] if "--twigs" in args else r"D:\Programs\The Grove - Twigs"
sys.path.insert(0, ADDON)
addon_utils.enable("TheGrove11", default_set=True, handle_error=lambda e: (_ for _ in ()).throw(e))
prefs = bpy.context.preferences.addons["TheGrove11"].preferences
prefs.twigs_path = TWIGS
prefs.textures_path = TWIGS + r"\TheGroveBarkTexturesPartA"
prefs.use_geometry_nodes = True
from TheGrove11.Presets import presets_path
from TheGrove11.Twigs import list_twigs

os.makedirs(os.path.join(OUT, "twigs"), exist_ok=True)


def plain(v):
    if isinstance(v, (bool, int, float, str)) or v is None:
        return v
    try:
        return [plain(x) for x in v]
    except TypeError:
        return getattr(v, "name", str(v))


rna = bpy.types.Collection.bl_rna.properties["THEGROVE11_Properties"].fixed_type
props = {}
for p in rna.properties:
    if p.identifier == "rna_type":
        continue
    e = dict(type=p.type)
    if p.type in ("BOOLEAN", "INT", "FLOAT"):
        e["default"] = plain(p.default_array) if getattr(p, "is_array", False) and p.array_length else p.default
    elif p.type == "ENUM":
        e["default"] = p.default if not p.is_enum_flag else sorted(p.default_flag)
    elif p.type == "STRING":
        e["default"] = p.default
    props[p.identifier] = e


added = None


def fresh():
    global added
    for o in list(bpy.data.objects):
        bpy.data.objects.remove(o)
    bpy.ops.the_grove.the_grove_11_add()
    pr = bpy.context.collection.THEGROVE11_Properties
    if added is None:
        added = {k: plain(getattr(pr, k)) for k, e in props.items() if e["type"] != "POINTER"}
    return pr


resolved, twig_files = {}, {}
for name in sorted(os.listdir(RECIPES)):
    if not name.endswith(".json"):
        continue
    recipe = json.load(open(os.path.join(RECIPES, name), encoding="utf-8"))
    for v in recipe["variants"]:
        pr = fresh()
        pr.presets_menu = recipe["preset"]
        twig = [t[0] for t in list_twigs(bpy.context) if recipe["twig"] in t[0]][0]
        pr.twig_menu = twig
        for key, value in list(recipe.get("params", {}).items()) + list(v.get("params", {}).items()):
            setattr(pr, key, value)
        resolved[v["name"]] = {k: plain(getattr(pr, k)) for k, e in props.items() if e["type"] != "POINTER"}
        if twig not in twig_files:
            roles = {r: getattr(pr, "twig_object_" + r) for r in ("end", "side", "upward", "dead")}
            meshes = {}
            for ob in {o for o in roles.values() if o}:
                me = ob.data
                me.calc_loop_triangles()
                uv = me.uv_layers.active.data
                images = {}
                for m in me.materials:
                    if m and m.use_nodes:
                        images[m.name] = sorted({bpy.path.abspath(n.image.filepath) for n in m.node_tree.nodes
                                                 if n.type == 'TEX_IMAGE' and n.image})
                meshes[ob.name] = dict(
                    v=[list(x.co) for x in me.vertices],
                    tris=[[list(t.vertices), [list(uv[l].uv) for l in t.loops], t.material_index, t.polygon_index]
                          for t in me.loop_triangles],
                    mats=[m.name if m else "" for m in me.materials], images=images)
            key = os.path.splitext(os.path.basename(twig))[0]
            twig_files[twig] = key
            with open(os.path.join(OUT, "twigs", key + ".json"), "w") as f:
                json.dump(dict(twig=twig, roles={r: (o.name if o else "") for r, o in roles.items()},
                               meshes=meshes), f)
        print(f"[data] {v['name']}", flush=True)

with open(os.path.join(OUT, "props.json"), "w") as f:
    json.dump(dict(presets=presets_path(), props=props, added=added, resolved=resolved, twigs=twig_files), f, indent=1)
print(f"[data] {len(resolved)} variants, {len(twig_files)} twigs", flush=True)
