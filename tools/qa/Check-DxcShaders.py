"""Compile every shader the Vulkan renderer can compile, with DXC to SPIR-V the way the engine does
(docs/dead-air/VULKAN_RENDERER.md, section 3), and compare two shader trees byte for byte.

Built on tools/qa/Check-ShaderLinkage.py: the same shader tree (the unpacked archive's r3 folder, the loose
overlay on top), the same pipelines (C++ r_Pass, .s scripts, uber_deffer), the same
permutations (the presets of gvk_shader_options.inl x bare/+game x skinning) and the same compile (the shader
library's: DXC's own preprocessor with the engine's includer, its SPIR-V arguments, the GRIZZLY_* macros).
The jobs:

  * every stage of every pipeline in every permutation, with the options its name carries;
  * every other shader file of the tree in every permutation (compute shaders, overrides, shaders content names);
  * with --console-extras, all of them again on Extreme+game with every other value of each option;
  * the renderer's native passes (da_dxc_compile_native, cs_6_5, HLSL 2021) as the list of options declares them;
  * with --loading, every pixel shader as the loading screen compiles one (gvk_loading.cpp: no engine
    macros, no optimisation flag).

A compile runs once per file, entry and the defines its include closure can see.

    python tools\\qa\\Check-DxcShaders.py                       # compile everything, report what fails
    python tools\\qa\\Check-DxcShaders.py --filter taa          # files with this in the name
    python tools\\qa\\Check-DxcShaders.py --out DIR             # every module (DIR\\spirv) and DIR\\index.txt
    python tools\\qa\\Check-DxcShaders.py --loose OTHER --against DIR   # another tree, compared with DIR

--against proves that a change of the shader sources changes nothing the renderer compiles: every job's
SPIR-V is compared with the index of an earlier run. A module without debug information holds no file name
or line, so equal code gives equal bytes; a job that fails in both runs is equal when the error is (its line
and column aside).

Exit code 1 when a shader does not compile or when --against finds a difference.
"""
import argparse
import concurrent.futures
import importlib.util
import os
import pathlib
import re
import sys
import threading
import time

REPO = pathlib.Path(__file__).resolve().parents[2]
_spec = importlib.util.spec_from_file_location("shader_linkage", pathlib.Path(__file__).with_name("Check-ShaderLinkage.py"))
L = importlib.util.module_from_spec(_spec)
_spec.loader.exec_module(L)

EXTS = ("vs", "ps", "gs", "hs", "ds", "cs")

# Every value of a setting or a switch that Extreme does not have, one at a time.
CONSOLE_EXTRAS = tuple((option, value) for option in L.OPTIONS.of("SETTING", "NUMBER", "SWITCH")
                       for place, value in enumerate(option.values)
                       if place != L.OPTIONS.pick("Extreme", option))


def console_defines(base, option, value):
    """The defines of a permutation with one option set to another value."""
    return tuple(d for d in base if d.split("=")[0] not in option.macros) + value


def native_passes(builder):
    """(path, defines) of every pass of the renderer's own in every permutation the list of options declares."""
    for path in builder.tree.passes():
        for defines in L.OPTIONS.native(builder.tokens(path).__contains__):
            yield path, defines


def collect_jobs(builder, args, perms):
    """key -> (kind, stage, name, defines), and the paths of the archives' files that no pipeline names. A key names the file
    and the defines in words that do not depend on the tree, so two trees' runs line up."""
    tree, jobs = builder.tree, {}
    wanted = (lambda name: args.filter.lower() in name.lower()) if args.filter else (lambda name: True)

    def path_of(stage, name):
        return f"{name.split('(')[0]}.{stage}".replace("\\", "/").lower()

    def add(stage, name, label, defines):
        path = path_of(stage, name)
        if wanted(path) and tree.lookup(path):
            jobs.setdefault(f"{stage} {path} [{label}]", ("engine", stage, name, defines))

    extreme = [p for p in L.PERMS if p[0] == "Extreme"]
    named = set()
    pipelines, _unresolved = L.collect(tree)
    for p in pipelines.values():
        extras = f" {','.join(p.extras)}" if p.extras else ""
        for label, _perm, defines in L.variants(p, tree, perms):
            for stage, name in p.stages.items():
                add(stage, name, label + extras, defines)
        base = next(d for label, _perm, d in L.variants(p, tree, extreme) if label == "Extreme+game")
        for stage, name in p.stages.items():
            named.add(path_of(stage, name))
            for option, value in CONSOLE_EXTRAS if args.console_extras else ():
                add(stage, name, f"Extreme+game, {option.id}: {' '.join(value) or 'off'}{extras}",
                    console_defines(base, option, value))
    # The files no pipeline names: compute shaders, overrides, shaders content names.
    files = [n for n in tree.files if n.rsplit(".", 1)[-1] in EXTS and not n.startswith(("rt/", "native/"))]
    base = next(d for label, _perm, d in L.define_sets(extreme) if label == "Extreme+game")
    unnamed = sorted(set(files) - named)
    for path in unnamed:
        name, stage = path.rsplit(".", 1)
        for label, _perm, defines in L.define_sets(perms):
            add(stage, name, label, defines)
        for option, value in CONSOLE_EXTRAS if args.console_extras else ():
            add(stage, name, f"Extreme+game, {option.id}: {' '.join(value) or 'off'}", console_defines(base, option, value))
    if not args.no_native:
        for path, defines in native_passes(builder):
            if wanted(path):
                jobs[f"native {path} [{','.join(defines)}]"] = ("native", "cs", path, defines)
    if args.loading:
        for path in sorted(n for n in tree.files if n.endswith(".ps")):
            if wanted(path):
                jobs[f"loading {path}"] = ("loading", "ps", path, ())
    return jobs, {path for path in unnamed if not (args.loose / path).is_file()}


def run_job(builder, job):
    kind, stage, name, defines = job
    if kind == "native":
        return builder.build_native(name, defines)
    if kind == "loading":
        return builder.build_loading(name)
    return builder.build(stage, name, defines)


def verdict(built):
    if built.missing:
        return "missing"
    return built.digest if built.digest else "error: " + (built.error or "no module")


def same(a, b):
    """Two verdicts agree: the same module, or the same error with its line and column aside."""
    if a == b:
        return True
    strip = lambda v: re.sub(r":\d+:\d+:", ":", v)  # noqa: E731
    return a.startswith("error:") and b.startswith("error:") and strip(a) == strip(b)


def main():
    ap = argparse.ArgumentParser(description=__doc__.split("\n\n")[0])
    ap.add_argument("--unpack", type=pathlib.Path, help="instead of the place \"unpacked\" (tools/places.py)")
    ap.add_argument("--loose", type=pathlib.Path, default=L.DEFAULT_LOOSE)
    ap.add_argument("--filter", default="", help="only files with this in the path")
    ap.add_argument("--perm", default="", help="only this permutation (Check-ShaderLinkage.PERMS names)")
    ap.add_argument("--jobs", type=int, default=os.cpu_count() or 4)
    ap.add_argument("--sm", default="6_6", help="the device's shader model (the engine caps it at 6.6)")
    ap.add_argument("--wave-lanes", type=int, default=32, help="GRIZZLY_WAVE_LANES (0 = a device without wave ops)")
    ap.add_argument("--plain", action="store_true", help="the -dxc_plain session: no wave path")
    ap.add_argument("--dxc-dir", type=pathlib.Path, default=L.DEFAULT_DXC_DIR)
    ap.add_argument("--console-extras", action="store_true", help="also every other value of each option, one at a time")
    ap.add_argument("--no-native", action="store_true", help="leave out the native passes")
    ap.add_argument("--loading", action="store_true", help="also every pixel shader as the loading screen compiles it")
    ap.add_argument("--out", type=pathlib.Path, help="write every module (spirv\\<sha256>.spv) and index.txt here")
    ap.add_argument("--against", type=pathlib.Path, help="compare with the index.txt an earlier run wrote there")
    args = ap.parse_args()
    unpack = args.unpack or L.find("unpacked")
    tree = L.Tree(unpack, args.loose)
    if not tree.files:
        sys.exit(f"no shader tree under {unpack} / {args.loose}")
    perms = [p for p in L.PERMS if not args.perm or p[0].lower() == args.perm.lower()]
    on_spirv = None
    if args.out:
        (args.out / "spirv").mkdir(parents=True, exist_ok=True)
        lock = threading.Lock()

        def on_spirv(digest, data):
            target = args.out / "spirv" / f"{digest}.spv"
            with lock:
                if not target.exists():
                    target.write_bytes(data)

    dxc = L.Dxc(tree, args.dxc_dir)
    model = L.session_model(args.sm)
    builder = L.Builder(dxc, tree, model, 0 if args.plain else args.wave_lanes, on_spirv)
    jobs, unnamed = collect_jobs(builder, args, perms)
    print(f"{len(jobs)} job(s); DXC {args.dxc_dir}, SM {model >> 4}.{model & 0xF}" +
          (", plain" if args.plain else f", {args.wave_lanes} wave lanes"), flush=True)
    started = time.time()
    results = {}
    with concurrent.futures.ThreadPoolExecutor(max_workers=max(1, args.jobs)) as pool:
        futures = {pool.submit(run_job, builder, job): key for key, job in jobs.items()}
        for done, fut in enumerate(concurrent.futures.as_completed(futures), 1):
            results[futures[fut]] = verdict(fut.result())
            if done % 5000 == 0:
                print(f"  {done}/{len(jobs)} in {time.time() - started:.0f} s", flush=True)
    keys = sorted(results)
    broken = [k for k in keys if results[k].startswith("error:")]
    # The archives hold shaders of renderers long gone, which nobody compiles.
    of_nobody = {k: f"{jobs[k][2]}.{jobs[k][1]}" for k in broken if jobs[k][0] == "engine"}
    of_nobody = {k: path for k, path in of_nobody.items() if path in unnamed}
    failed = [k for k in broken if k not in of_nobody]
    print(f"{len(keys)} job(s), {builder.unique()} unique compile(s), {len(failed)} failed, "
          f"{time.time() - started:.0f} s")
    if of_nobody:
        print("of the archives, named by no pipeline and not compiled: " + ", ".join(sorted(set(of_nobody.values()))))
    if failed:
        print("\n== Shaders that do not compile")
        by_error = {}
        for k in failed:
            kind, _, rest = k.partition(" ")
            by_error.setdefault((kind + " " + rest.partition(" [")[0], results[k]), []).append(k)
        for (what, error), members in sorted(by_error.items()):
            print(f"{what}: {error[len('error: '):]}\n    in {len(members)} job(s), e.g. {members[0]}")
    if args.out:
        with open(args.out / "index.txt", "w", encoding="utf-8", newline="\n") as f:
            for k in keys:
                f.write(f"{k}\t{results[k]}\n")
        print(f"\nindex: {args.out / 'index.txt'}")
    differ = 0
    if args.against:
        before = {}
        for line in (args.against / "index.txt").read_text("utf-8").splitlines():
            k, _, v = line.partition("\t")
            before[k] = v
        common = [k for k in keys if k in before]
        changed = [k for k in common if not same(results[k], before[k])]
        only_now = [k for k in keys if k not in before]
        only_then = [k for k in before if k not in results]
        differ = len(changed) + len(only_now) + len(only_then)
        print(f"\nagainst {args.against}: {len(common) - len(changed)} identical, {len(changed)} different, "
              f"{len(only_now)} only in this run, {len(only_then)} only in that one")
        for title, items in (("Different", changed), ("Only in this run", only_now), ("Only in that one", only_then)):
            if items:
                print(f"\n== {title}")
                for k in items[:200]:
                    print(f"    {k}\n        now  {results.get(k, '-')[:160]}\n        then {before.get(k, '-')[:160]}")
                if len(items) > 200:
                    print(f"    ... {len(items) - 200} more")
    return 1 if failed or differ else 0


if __name__ == "__main__":
    sys.exit(main())
