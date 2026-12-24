"""Takes out of a build folder what no build reads any more.

    python tools/build/sweep.py [--build build/ninja-x64] [--cap-gb 40] [--dry-run]

Ninja and the compiler remove nothing they stopped needing. Removed here:
  - what an earlier build made and no configuration makes today (ninja's cleandead asks one configuration, and would take the
    objects of the others with it);
  - the build files and the folders of configurations CMakePresets.json no longer has;
  - debug and link databases whose program is gone;
  - over the cap, the whole of the configuration that was built longest ago, never the newest.
Nothing outside of the build folder and the folder of its programs is touched, so a build after a sweep has nothing to do again.
"""
import argparse
import json
import os
import pathlib
import re
import shutil
import subprocess
import sys

REPO = pathlib.Path(__file__).resolve().parents[2]
# The name of a configuration as a folder: CMake's own and those this repository once had.
CONFIGURATION = re.compile(r"(?:build|impl)-(\w+)\.ninja$")


def configurations():
    presets = json.loads((REPO / "CMakePresets.json").read_text(encoding="utf-8"))["configurePresets"]
    return next(p["cacheVariables"]["CMAKE_CONFIGURATION_TYPES"].split(";") for p in presets if "cacheVariables" in p)


class Sweep:
    def __init__(self, build, dry):
        # A tree that keeps its programs to itself has them in bin (cmake/XRay.Build.cmake).
        own = build / "bin"
        self.build, self.programs, self.dry = build, own if own.is_dir() else REPO / "bin" / "x64", dry
        self.count = self.bytes = 0
        cache = (build / "CMakeCache.txt").read_text(encoding="utf-8", errors="replace")
        self.ninja = re.search(r"^CMAKE_MAKE_PROGRAM:\w+=(.+)$", cache, re.M)[1]

    def size(self, path):
        if path.is_dir():
            return sum(e.stat().st_size for e in path.rglob("*") if e.is_file())
        return path.stat().st_size

    def remove(self, path, why):
        real = path.resolve()
        if not any(real.is_relative_to(root.resolve()) and real != root.resolve() for root in (self.build, self.programs)):
            return
        size = self.size(path)
        try:
            if not self.dry:
                shutil.rmtree(path) if path.is_dir() else path.unlink()
        except OSError as error:  # a program that runs keeps its files
            print(f"kept {path}: {error.strerror}")
            return
        self.count += 1
        self.bytes += size
        if self.dry or size > 100 << 20:
            print(f"  {size / (1 << 20):8.1f} MB  {why}: {path}")

    def made_today(self, names):
        made = set()
        for name in names:
            out = subprocess.run([self.ninja, "-C", str(self.build), "-f", f"build-{name}.ninja", "-t", "targets", "all"],
                                 capture_output=True, encoding="utf-8", errors="replace", check=True).stdout
            made |= {self.key(line.rsplit(": ", 1)[0]) for line in out.splitlines() if ": " in line}
        return made

    def key(self, path):
        return os.path.normcase(os.path.normpath(os.path.join(self.build, path)))

    def dead_outputs(self, names):
        log = self.build / ".ninja_log"
        if not log.is_file():
            return
        made = self.made_today(names)
        rows = (line.split("\t") for line in log.read_text(encoding="utf-8", errors="replace").splitlines()[1:])
        for output in sorted({row[3] for row in rows if len(row) > 3 and self.key(row[3]) not in made}):
            path = self.build / output
            if path.is_file():
                self.remove(path, "nothing makes it")

    def old_configurations(self, names):
        gone = set()
        for folder in (self.build, self.build / "CMakeFiles"):
            for path in folder.glob("*.ninja"):
                name = CONFIGURATION.match(path.name)
                if name and name[1] not in names:
                    gone.add(name[1])
                    self.remove(path, "no such configuration")
        for folder, folders, _ in os.walk(self.build):
            for name in [f for f in folders if f in gone]:
                folders.remove(name)
                self.remove(pathlib.Path(folder, name), "no such configuration")
        if self.programs.is_dir():
            for path in self.programs.iterdir():
                if path.name in gone:
                    self.remove(path, "no such configuration")

    def orphans(self):
        for folder in self.programs.iterdir() if self.programs.is_dir() else ():
            files = [path for path in folder.rglob("*") if path.is_file()]
            programs = {path.stem.lower() for path in files if path.suffix.lower() in (".exe", ".dll")}
            for path in files:
                if path.suffix.lower() in (".pdb", ".ilk", ".exp") and path.stem.lower() not in programs:
                    self.remove(path, "its program is gone")

    def cap(self, names, limit):
        folders = {name: [] for name in names}
        for folder, inside, _ in os.walk(self.build):
            for name in [f for f in inside if f in folders]:
                inside.remove(name)
                folders[name].append(pathlib.Path(folder, name))
        used, newest = {}, {}
        for name, paths in folders.items():
            files = [entry.stat() for path in paths for entry in path.rglob("*") if entry.is_file()]
            used[name], newest[name] = sum(f.st_size for f in files), max((f.st_mtime for f in files), default=0)
        for name in sorted(names, key=newest.get)[:-1]:
            if sum(used.values()) <= limit:
                break
            for path in folders[name]:
                self.remove(path, "over the cap, built longest ago")
            used[name] = 0


def main():
    args = argparse.ArgumentParser(description=__doc__, formatter_class=argparse.RawDescriptionHelpFormatter)
    args.add_argument("--build", type=pathlib.Path, default=REPO / "build" / "ninja-x64")
    args.add_argument("--cap-gb", type=float, default=40)
    args.add_argument("--dry-run", action="store_true")
    args = args.parse_args()
    names = [name for name in configurations() if (args.build / f"build-{name}.ninja").is_file()]
    if not names:
        return 0
    sweep = Sweep(args.build.resolve(), args.dry_run)
    sweep.old_configurations(configurations())
    sweep.dead_outputs(names)
    sweep.orphans()
    sweep.cap(names, args.cap_gb * (1 << 30))
    if sweep.count:
        print(f"swept: {sweep.count} files and folders, {sweep.bytes / (1 << 20):.0f} MB{' (nothing removed)' if args.dry_run else ''}")
    return 0


if __name__ == "__main__":
    sys.exit(main())
