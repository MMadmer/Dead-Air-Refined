# Copyright (c) 2026 Grizzly
# Released under the MIT licence, see License.txt
"""Hold what the shader checks compile to what the renderer compiles, without compiling.

GrizzlyShaders names every permutation a release brings and what the shader library runs the compiler with for it. Of the
same shader tree Check-ShaderLinkage.py, which the other shader checks are built on, has to make

  * the same command of every permutation: the entry, the target, the language, the macros, the arguments, their order;
  * the same permutations of every native pass;
  * of every quality preset a permutation that is among them.

    python tools\\qa\\Check-ShaderCommands.py [--unpack FOLDER] [--program FILE]

Exit code 1 when anything differs.
"""
import argparse
import importlib.util
import pathlib
import subprocess
import sys

REPO = pathlib.Path(__file__).resolve().parents[2]
sys.path.insert(0, str(REPO / "tools"))
from places import known  # noqa: E402

_spec = importlib.util.spec_from_file_location("shader_linkage", pathlib.Path(__file__).with_name("Check-ShaderLinkage.py"))
L = importlib.util.module_from_spec(_spec)
_spec.loader.exec_module(L)


def listed(program, tree):
    """(path, command) of every permutation the program declares for the tree."""
    said = subprocess.run([program, "list", *tree.folders], capture_output=True, text=True, encoding="utf-8", timeout=300)
    if said.returncode:
        sys.exit(f"{program}: {said.stderr.strip() or said.stdout.strip()}")
    return [(path, command) for path, *command in (line.split("\t") for line in said.stdout.splitlines())]


def macros_of(command):
    """(what the permutation says itself, the wave lanes of its session)."""
    fixed = command.index(L.LIBRARY_ARGS[0])
    defines = [command[i + 1] for i in range(fixed) if command[i] == "-D"]
    own = defines[:defines.index("GRIZZLY_DXC=1")]
    lanes = next((d.split("=")[1] for d in defines[len(own):] if d.startswith("GRIZZLY_WAVE_LANES=")), "0")
    return tuple(own), int(lanes)


def main():
    ap = argparse.ArgumentParser(description=__doc__.split("\n\n")[0])
    ap.add_argument("--unpack", type=pathlib.Path, default=known("unpacked"),
                    help="the original's shaders; without them this repository's alone")
    ap.add_argument("--loose", type=pathlib.Path, default=L.DEFAULT_LOOSE)
    ap.add_argument("--program", type=pathlib.Path, default=REPO / "bin" / "x64" / "Release" / "GrizzlyShaders.exe")
    args = ap.parse_args()
    tree = L.Tree(args.unpack, args.loose)
    permutations = listed(args.program, tree)
    if not permutations:
        sys.exit("the program declares nothing for this tree")

    builders, wrong, declared = {}, {}, {}  # wrong: what differs of a shader
    for path, command in permutations:
        defines, lanes = macros_of(command)
        builder = builders.setdefault(lanes, L.Builder(None, tree, L.session_model("6_6"), lanes))
        if not lanes:
            declared.setdefault(path, set()).add(defines)
        name, _, stage = path.rpartition(".")
        _, request = builder.native(path, defines) if stage == "hlsl" else builder.engine(stage, name, defines)
        mine = request.command() if request else ["no such file"]
        if mine != command:
            at = next((i for i, (a, b) in enumerate(zip(mine, command)) if a != b), min(len(mine), len(command)))
            wrong.setdefault(path, []).append(f"{' '.join(mine[at:at + 3])} here, {' '.join(command[at:at + 3])} in the "
                                              f"library, with {' '.join(defines) or 'no macro'}")

    plain = builders.setdefault(0, L.Builder(None, tree, L.session_model("6_6"), 0))
    of_pass = {macro for option in L.OPTIONS.of("PASS") for macro in option.macros}
    for path, combinations in declared.items():
        reads = plain.tokens(path).__contains__
        if path.endswith(".hlsl"):
            if set(L.OPTIONS.native(reads)) != combinations:
                wrong.setdefault(path, []).append(f"{len(L.OPTIONS.native(reads))} permutations here, {len(combinations)} "
                                                  "in the library")
            continue
        settings = {frozenset(d for d in defines if reads(d.split("=")[0]) and d.split("=")[0] not in of_pass)
                    for defines in combinations}
        for preset in L.OPTIONS.presets:
            own = frozenset(d for d in L.OPTIONS.constants + L.OPTIONS.preset(preset) if reads(d.split("=")[0]))
            if own not in settings:
                wrong.setdefault(path, []).append(f"the preset {preset} is no permutation of the library's: "
                                                  + " ".join(sorted(own)))
    for path in tree.passes():
        if path not in declared:
            wrong[path] = ["a pass the library does not declare"]

    for path, said in list(wrong.items())[:40]:
        print(f"{path}: {said[0]}" + (f" ({len(said) - 1} more)" if len(said) > 1 else ""))
    print(f"{len(permutations)} permutations of {len(declared)} shaders, {len(wrong)} of them differ")
    return 1 if wrong else 0


if __name__ == "__main__":
    sys.exit(main())
