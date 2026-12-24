"""A SpeedTree model of the game from its recipe: the project, then the Modeler's own .st9 export (tools/trees/FORMAT.md).

    python -I build_st.py <recipe.json> <work dir> [--out <dir>] [--project-only]

The recipe is the text form of a SpeedTree project (`spm.py`, the local SpeedTree tools): the project is made anew
from the Modeler's blank tree every time, so the recipe is the whole tree. Its textures only show the tree in the
Modeler; the game draws it in the species' own layers. `--out` takes the exported model (the work dir otherwise);
the textures the export writes are removed. The levels' figures are printed as the engine will read them.

`levels.json` is every species' levels of detail: how many, how the Modeler thins the wood and the leaves from one
to the next (`tree` for the tree's own settings, `branch` and `leaf` for every generator made from a trunk, a branch
or a leaf template; a recipe's own value wins), and the triangles a level may hold (`budget`). A model over its
budget is written and the run ends with 1: the engine's cost is the levels', whatever the species. `{speedtree}` in a recipe
is the Modeler's folder (tools/places.py).
"""
import argparse
import json
import shutil
import struct
import subprocess
import sys
from pathlib import Path

HERE = Path(__file__).resolve().parent
sys.path[:0] = [str(HERE), str(HERE.parents[1])]
from places import find  # noqa: E402

MODELER = find("speedtree", "win64", "SpeedTree_Modeler.exe")
SPM = find("speedtree_spm")
BLANK = MODELER.parents[1] / "tree_templates" / "Games" / "Blank.spm"


def table(data, at):
    count = struct.unpack_from("<I", data, at)[0]
    return [at + offset for offset in struct.unpack_from(f"<{count}I", data, at + 4)]


def levels(path):
    """Each level of detail of an exported model: its vertices, wood and foliage triangles, leaves and height (m)."""
    data = path.read_bytes()
    if data[:16] != b"SpeedTree9______":
        raise SystemExit(f"{path.name} is not a SpeedTree 9 model.")
    root = table(data, 16)
    unit = struct.unpack_from("<f", data, table(data, root[3])[1])[0]
    two_sided = [bool(data[table(data, material)[1]]) for material in table(data, root[10])]
    out = []
    for level in table(data, root[5]):
        vertices, indices, draws = table(data, level)
        count = struct.unpack_from("<I", data, vertices)[0]
        calls = struct.unpack_from("<I", data, draws)[0]
        wood = foliage = 0
        leaves = set()
        top = 0.0
        for call in range(calls):
            material, _, first, number = struct.unpack_from("<4I", data, draws + 4 + 16 * call)
            if not two_sided[material]:
                wood += number // 3
                continue
            foliage += number // 3
            for index in struct.unpack_from(f"<{number}I", data, indices + 4 + 4 * first):
                leaves.add(data[vertices + 4 + 144 * index:vertices + 16 + 144 * index])
        for vertex in range(0, count, max(1, count // 20000)):
            anchor_y, offset_y = struct.unpack_from("<f", data, vertices + 8 + 144 * vertex)[0], struct.unpack_from("<f", data, vertices + 20 + 144 * vertex)[0]
            top = max(top, (anchor_y + offset_y) * unit)
        out.append(dict(vertices=count, wood=wood, foliage=foliage, leaves=len(leaves), height=top))
    return out


def with_levels(recipe, shared):
    """The recipe with the shared levels of detail under its own values."""
    for name, generator in recipe.get("generators", {}).items():
        source = generator.get("from", "")
        kind = "tree" if name == "Tree" else "leaf" if "Leaves" in source else "branch" if "Branches" in source or "Trunks" in source else None
        for key, value in shared.get(kind, {}).items() if kind else ():
            generator.setdefault(key, value)
    recipe.setdefault("generators", {}).setdefault("Tree", dict(shared["tree"]))
    return recipe


def build(recipe, work, out, project_only=False, quiet=False):
    """The recipe's model: its project made in `work`, its .st9 in `out`; returns the model's path."""
    name = recipe.stem
    work.mkdir(parents=True, exist_ok=True)
    project = work / f"{name}.spm"
    shutil.copyfile(BLANK, project)
    for mesh in HERE.glob("*.obj"):
        shutil.copyfile(mesh, work / mesh.name)
    text = json.loads(recipe.read_text(encoding="utf-8").replace("{speedtree}", find("speedtree").as_posix()))
    for mesh in text.get("meshes", {}).values():
        species = mesh["Filename"].removeprefix("leaf_").removesuffix(".obj")
        if not (HERE / mesh["Filename"]).is_file():
            import habits

            (work / mesh["Filename"]).write_text(habits.leaf_mesh(species), encoding="utf-8")
    shared = json.loads((HERE / "levels.json").read_text(encoding="utf-8"))
    merged = work / f"{name}.recipe.json"
    merged.write_text(json.dumps(with_levels(text, shared)), encoding="utf-8")
    applied = subprocess.run([sys.executable, "-I", str(SPM), "apply", str(project), str(merged)], capture_output=True, text=True)
    if applied.returncode:
        raise SystemExit(f"The recipe was not applied: {(applied.stdout + applied.stderr)[-1500:]}")
    if project_only:
        return None
    out = out.resolve()
    out.mkdir(parents=True, exist_ok=True)
    model = out / f"{name}.st9"
    model.unlink(missing_ok=True)
    # (With several of them at work one Modeler now and then ends without a file, or with one that holds no tree.)
    for _ in range(3):
        try:
            subprocess.run([str(MODELER), str(project.resolve()), "-export_game", str(model)], capture_output=True, timeout=900)
        except subprocess.TimeoutExpired:
            raise SystemExit("The Modeler did not finish the export in 15 minutes.")
        if model.is_file() and model.stat().st_size > 65536:
            break
    else:
        raise SystemExit("The Modeler exported nothing.")
    for texture in out.glob("*.png"):
        if texture.stem.rsplit("_", 1)[-1] in ("Color", "Normal", "Extra", "Subsurface", "Opacity", "Gloss"):
            texture.unlink(missing_ok=True)
    if not quiet:
        print(f"{model.name}: {model.stat().st_size / 1048576:.1f} MB")
    return model


def main():
    parser = argparse.ArgumentParser(description=__doc__, formatter_class=argparse.RawDescriptionHelpFormatter)
    parser.add_argument("recipe", type=Path)
    parser.add_argument("work", type=Path)
    parser.add_argument("--out", type=Path)
    parser.add_argument("--project-only", action="store_true")
    args = parser.parse_args()
    model = build(args.recipe, args.work, args.out or args.work, args.project_only)
    if not model:
        return
    shared = json.loads((HERE / "levels.json").read_text(encoding="utf-8"))
    over = False
    found = levels(model)
    for index, level in enumerate(found):
        budget = shared["budget"][index] if index < len(shared["budget"]) else None
        late = budget and (level["wood"] > budget["wood"] or level["foliage"] > budget["foliage"])
        over = over or bool(late)
        print(f" level {index}: {level['vertices']} vertices, {level['wood']} wood + {level['foliage']} foliage triangles, "
              f"{level['leaves']} leaves, {level['height']:.1f} m" + (f"  OVER {budget['wood']} + {budget['foliage']}" if late else ""))
    # A small tree may end early: the Modeler leaves out a level that would hold what the one before holds.
    if len(found) != len(shared["budget"]) and (not found or found[-1]["wood"] > shared["budget"][-1]["wood"]):
        raise SystemExit(f"The model has {len(found)} levels of detail, levels.json asks for {len(shared['budget'])}.")
    if over:
        raise SystemExit(1)


if __name__ == "__main__":
    main()
