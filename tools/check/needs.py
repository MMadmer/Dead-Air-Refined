# Copyright (c) 2026 Grizzly
# Released under the MIT licence, see License.txt
"""What a check needs of the machine, by the names tools/check/checks.ini uses: whether it is there, what to do when it is
not, and how the build makes it."""
import functools
import importlib.util
import os
import shutil
import subprocess
import sys
from dataclasses import dataclass, field
from pathlib import Path

ROOT = Path(__file__).resolve().parents[2]
WINDOWS = os.name == "nt"
# When the build of a target last answered: a target that needed nothing keeps the time of its file.
BUILT = ROOT / "build/check/built"


@dataclass(frozen=True)
class Need:
    says: str
    # A program made here: the target and the configuration ("" is the one the checks run in), where it lies and what it is
    # made of.
    program: str = ""
    target: str = ""
    config: str = ""
    made_of: tuple = ()
    preset: str = ""
    linux: bool = False
    windows: bool = True
    where: object = field(default=None, compare=False)  # says why the machine lacks it, or None

    def path(self, config):
        return ROOT / self.program.format(bin=folder(self.config or config)) if self.program else None

    def made_here(self):
        """Whether it is a program this system builds."""
        return bool(self.program) and (self.windows if WINDOWS else self.linux)

    def lacking(self, config):
        """Why a check that needs this cannot run, or None."""
        if self.where:
            return self.where()
        if not self.made_here():
            return f"built only on {'Linux' if WINDOWS else 'Windows'}: {self.says}"
        path = self.path(config)
        if not path.is_file():
            return f"not built: {self.says} (--build)"
        if self.made_of and (newer := newest(self.made_of)) and newer[0] > max(path.stat().st_mtime, answered(self, config)):
            return f"older than {newer[1]}: {self.says} (--build)"
        return None


def folder(config):
    """Where the build of a configuration puts its programs (cmake/XRay.Build.cmake)."""
    return f"bin/x64/{config}" if WINDOWS else str(Path.home() / "grizzly-build" / ROOT.name / "bin" / config)


def exe(name):
    return "{bin}/" + name + (".exe" if WINDOWS else "")


@functools.lru_cache(None)
def newest(places):
    """The file of the sources below these folders that was written last: (time, path)."""
    found = []
    for name in subprocess.run(["git", "ls-files", "-z", "--", *places, ":!*.md"], cwd=ROOT, capture_output=True, text=True,
                               encoding="utf-8", check=True).stdout.split("\0")[:-1]:
        if os.path.isdir(ROOT / name):  # a submodule: this repository knows only its revision
            for folder, below, files in os.walk(ROOT / name):
                below[:] = [one for one in below if one != ".git"]
                found += [(os.stat(os.path.join(folder, file)).st_mtime, name) for file in files]
        elif os.path.isfile(ROOT / name):
            found.append((os.stat(ROOT / name).st_mtime, name))
    return max(found, default=None)


def stamp(need, config):
    return BUILT / f"{need.preset or 'tree'}-{need.config or config}-{need.target or Path(need.program).name}"


def answered(need, config):
    path = stamp(need, config)
    return path.stat().st_mtime if path.is_file() else 0


def program(name, says=None):
    return Need(says or name, where=lambda: None if shutil.which(name) else f"{says or name} is not in PATH")


def module(name, imported=None):
    return Need(f"Python's {name}", where=lambda: None if importlib.util.find_spec(imported or name) else f"no {name}: python -m pip install -r tools/check/requirements.txt")


def history():
    """A runner's checkout is one commit."""
    said = subprocess.run(["git", "rev-parse", "--is-shallow-repository"], cwd=ROOT, capture_output=True, text=True)
    return None if said.stdout.strip() == "false" else "this checkout has no history: git fetch --unshallow"


def msvc():
    finder = Path(os.environ.get("ProgramFiles(x86)", "")) / "Microsoft Visual Studio/Installer/vswhere.exe"
    return None if WINDOWS and finder.is_file() else "Visual Studio is not installed"


SOURCES = ("src", "cmake", "Externals", "CMakeLists.txt")
NEEDS = {
    "windows": Need("Windows", where=lambda: None if WINDOWS else "only on Windows"),
    "linux": Need("Linux", where=lambda: "only on Linux" if WINDOWS else None),
    "gpu": Need("a graphics card with Vulkan", where=lambda: None if WINDOWS else "only on Windows"),
    "network": Need("the network", where=lambda: None),
    "history": Need("the history of the repository", where=history),
    "msvc": Need("Visual Studio with C++", where=msvc),
    "pwsh": program("pwsh", "PowerShell 7"),
    "go": program("go", "Go"),
    "7z": program("7z", "7-Zip"),
    "numpy": module("numpy"),
    "pillow": module("Pillow", "PIL"),
    "zstandard": module("zstandard"),
    "luajit": Need("the engine's LuaJIT as a library", exe("tools/LuaJIT").replace(".exe", ".dll"), "LuaJIT",
                   made_of=("Externals/LuaJIT", "Externals/LuaJIT-proj")),
    "tests": Need("GrizzlyTests", exe("GrizzlyTests"), "GrizzlyTests", made_of=SOURCES, linux=True),
    "tests_release": Need("GrizzlyTests of Release", exe("GrizzlyTests"), "GrizzlyTests", "Release", SOURCES),
    "sound": Need("GrizzlySound", exe("GrizzlySound"), "GrizzlySound", made_of=SOURCES),
    "delta": Need("GrizzlyDelta", exe("GrizzlyDelta"), "GrizzlyDelta", made_of=SOURCES),
    "delta_release": Need("GrizzlyDelta of Release", exe("GrizzlyDelta"), "GrizzlyDelta", "Release", SOURCES),
    "pack": Need("GrizzlyPack of Release", exe("GrizzlyPack"), "GrizzlyPack", "Release", SOURCES),
    "shader_tool": Need("GrizzlyShaders of Release", exe("GrizzlyShaders"), "GrizzlyShaders", "Release", SOURCES),
    "release": Need("the game of Release", exe("xrEngine"), "xr_3da", "Release", SOURCES),
    "asan": Need("the tests under AddressSanitizer", "build/asan/bin/Dev/GrizzlyTests.exe", "GrizzlyTests,GrizzlyFuzz,GrizzlyFuzzGame",
                 "Dev", SOURCES, "windows-x64-asan"),
    "updater": Need("DeadAirUpdater of Release", exe("DeadAirUpdater"), "DeadAirUpdater", "Release",
                    ("packaging/dead-air-x64/installer", "src/xrContentSync", "src/xrNet", "Externals/zlib", "Externals/zstd", "cmake")),
    "setup_linux": Need("the setup of Linux", exe("dead-air-setup"), "DeadAirSetup",
                        made_of=("packaging/dead-air-x64/linux", "src/xrContentSync", "src/xrNet", "Externals/zlib", "Externals/zstd", "cmake"), linux=True, windows=False),
    "launcher": Need("the uninstaller of Release", exe("Uninstall Dead Air Refined"), "DeadAirLauncher", "Release",
                     ("packaging/dead-air-x64/installer", "src/xrCore/ProductVersion.h", "cmake")),
}


def pwsh(script, *arguments):
    return ["pwsh", "-NoProfile", "-NonInteractive", "-File", str(ROOT / script), *arguments]


def orders(names, config):
    """What makes these needs: (the needs, the commands) one after another."""
    trees = {}
    for need in (NEEDS[name] for name in names if NEEDS[name].program):
        trees.setdefault((need.preset, need.config or config), []).append(need)
    for (preset, of), needs in trees.items():
        targets = list(dict.fromkeys(target for need in needs for target in need.target.split(",")))
        if WINDOWS:
            where = ["-Preset", preset] if preset else ["-Configuration", of]
            yield needs, [pwsh("tools/build/build_x64.ps1", *where, "-Target", ",".join(targets))]
        else:
            yield needs, [["cmake", "--preset", "linux-x64"], ["cmake", "--build", "--preset", f"linux-x64-{of.lower()}", "--target", *targets]]
