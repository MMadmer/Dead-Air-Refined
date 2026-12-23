# Copyright (c) 2026 Grizzly
# Released under the MIT licence, see License.txt
"""Updates of the game from end to end, without the game: made-up releases with their packs, the release
mock (tools/qa/release-mock, Go), the client's own code (GrizzlyDelta --update) and the real updater.

  python tools/qa/test_update_pack.py --tool <GrizzlyDelta.exe> --updater <DeadAirUpdater.exe>
                                      [--work <folder>] [--only <word of a case's name>]

A release's program is the tool itself with bytes of its code changed, so an image patch has a real
program to work on. The bytes a case fetched are what the mock says it sent.
"""

import argparse
import ctypes
import hashlib
import json
import os
import random
import shutil
import socket
import subprocess
import sys
import tempfile
import time
import zipfile
from ctypes import wintypes
from pathlib import Path

ROOT = Path(__file__).resolve().parents[2]
PORT = 8797
NO_WINDOW = getattr(subprocess, "CREATE_NO_WINDOW", 0)
MAINTENANCE = ".dead-air-x64/Dead-Air-Refined-Maintenance.exe"

# The maintenance program of the made-up releases: it does nothing, or, with a file "hold" beside the
# game folder, says it was reached and never ends - the moment in which the updater is killed.
STUB = """package main

import (
	"os"
	"path/filepath"
	"strings"
	"time"
)

func main() {
	for _, argument := range os.Args[1:] {
		if folder, found := strings.CutPrefix(argument, "/TARGET="); found {
			hold := filepath.Join(filepath.Dir(folder), "hold")
			if _, err := os.Stat(hold); err == nil {
				os.WriteFile(hold+".reached", nil, 0o644)
				time.Sleep(time.Minute)
			}
		}
	}
}
"""

failures = 0


def check(condition, what):
    global failures
    print(f"  {'ok  ' if condition else 'FAIL'} {what}", flush=True)
    failures += not condition


def sha256(data):
    return hashlib.sha256(data).hexdigest()


def edited(data, seed, spots, step):
    """The file with a few runs of bytes changed, `step` bytes apart from the middle on."""
    out, noise = bytearray(data), random.Random(seed)
    for spot in range(spots):
        at = len(out) // 4 + spot * step
        out[at:at + 4] = noise.randbytes(4)
    return bytes(out)


def made_releases(work, tool, stub, updater):
    noise = random.Random(170)
    words = [noise.randbytes(noise.randrange(3, 12)).hex().encode() for _ in range(4000)]
    archive = b" ".join(noise.choice(words) for _ in range(700_000))
    code = tool.read_bytes()
    common = {MAINTENANCE: stub, "DeadAirUpdater.exe": updater, ".dead-air-x64/content-manifest.txt": b"schema=dead-air-refined.content/1\n",
              "same.txt": b"never changes"}
    one = common | {"game.exe": code, "database/xtra.xdb0": archive, "changed.txt": b"one\n" * 900,
                    "second.txt": b"early\n" * 3000, "old/deep/dropped.txt": b"goes away"}
    two = one | {"game.exe": edited(code, 2, 6, 5000), "second.txt": noise.randbytes(9000).hex().encode()}
    three = two | {"game.exe": edited(two["game.exe"], 3, 9, 7000), "database/xtra.xdb0": edited(archive, 4, 5, 300_000),
                   "changed.txt": b"three\n" * 900, "new/added.txt": b"new here"}
    del three["old/deep/dropped.txt"]
    releases = {"1.0.1": one, "1.0.2": two, "1.0.3": three}
    for version, files in releases.items():
        folder = work / "releases" / version
        folder.mkdir(parents=True)
        rows = "".join(f"{sha256(data)}\t{len(data)}\t{name}\n" for name, data in sorted(files.items()))
        with zipfile.ZipFile(folder / f"Dead-Air-Refined-{version}-Update.zip", "w", zipfile.ZIP_DEFLATED) as out:
            for name, data in sorted(files.items()):
                out.writestr(name, data)
            out.writestr("update-manifest.txt", f"schema=dead-air-refined.update/1\nversion={version}\n{rows}")
    return releases


def asset(work, version, extension):
    return work / "releases" / version / f"Dead-Air-Refined-{version}-Update.{extension}"


def make_pack(work, tool, version, base, older):
    arguments = [sys.executable, ROOT / "tools/package/update_pack.py", "--tool", tool, "engine",
                 "--archive", asset(work, version, "zip"), "--out", asset(work, version, "pack")]
    if base:
        arguments += ["--base", asset(work, base, "zip")]
    for name in older:
        arguments += ["--older-pack", asset(work, name, "pack")]
    subprocess.run([str(item) for item in arguments], check=True, stdout=subprocess.DEVNULL, creationflags=NO_WINDOW)


def list_assets(work, version, *extensions):
    folder = work / "releases" / version
    lines = [f"{sha256(path.read_bytes())} {path.stat().st_size} {path.name}\n"
             for path in (asset(work, version, extension) for extension in extensions)]
    (folder / "assets.txt").write_text("".join(lines), newline="\n")


def install(folder, version, files):
    shutil.rmtree(folder, ignore_errors=True)
    for name, data in files.items():
        path = folder / name
        path.parent.mkdir(parents=True, exist_ok=True)
        path.write_bytes(data)
    control = folder / ".dead-air-x64"
    (control / "port-version.txt").write_text(version)
    (control / "runtime-files.txt").write_text("\r\n".join(sorted(files)) + "\r\n", newline="")


def tree(folder):
    """What the installation holds, but for the service files the updater keeps for itself."""
    own = {".dead-air-x64/port-version.txt", ".dead-air-x64/runtime-files.txt", ".dead-air-x64/managed-files.txt"}
    found = {path.relative_to(folder).as_posix(): path.read_bytes() for path in folder.rglob("*") if path.is_file()}
    return {name: data for name, data in found.items() if name not in own and "/update-cache/" not in f"/{name}"}


class Startup(ctypes.Structure):
    _fields_ = [("cb", wintypes.DWORD), ("reserved", wintypes.LPWSTR), ("desktop", wintypes.LPWSTR), ("title", wintypes.LPWSTR),
                ("numbers", wintypes.DWORD * 8), ("show", wintypes.WORD), ("reserved_size", wintypes.WORD),
                ("handles", wintypes.HANDLE * 4)]


class Hidden:
    """A program on a desktop of its own: the updater says a failure in a message box."""

    desktop = "GrizzlyUpdateQA"
    kept = None

    def __init__(self, arguments):
        user, self.kernel = ctypes.WinDLL("user32", use_last_error=True), ctypes.WinDLL("kernel32", use_last_error=True)
        user.CreateDesktopW.restype = wintypes.HANDLE
        self.kernel.WaitForSingleObject.argtypes = wintypes.HANDLE, wintypes.DWORD
        self.kernel.GetExitCodeProcess.argtypes = wintypes.HANDLE, ctypes.POINTER(wintypes.DWORD)
        self.kernel.TerminateProcess.argtypes = wintypes.HANDLE, wintypes.UINT
        Hidden.kept = Hidden.kept or user.CreateDesktopW(self.desktop, None, None, 0, 0x10000000, None)
        startup, process = Startup(desktop=self.desktop), (ctypes.c_uint64 * 3)()
        startup.cb = ctypes.sizeof(startup)
        line = ctypes.create_unicode_buffer(subprocess.list2cmdline([str(item) for item in arguments]))
        if not self.kernel.CreateProcessW(None, line, None, None, False, 0, None, None, ctypes.byref(startup), process):
            raise ctypes.WinError(ctypes.get_last_error())
        self.process = wintypes.HANDLE(process[0])

    def wait(self, seconds=60):
        """The exit code; None when it is still there after so long, and then it is ended."""
        if self.kernel.WaitForSingleObject(self.process, int(seconds * 1000)):
            self.kill()
            return None
        code = wintypes.DWORD()
        self.kernel.GetExitCodeProcess(self.process, ctypes.byref(code))
        return code.value

    def kill(self):
        self.kernel.TerminateProcess(self.process, 1)
        self.kernel.WaitForSingleObject(self.process, 5000)


class Mock:
    def __init__(self, work, *options):
        self.log = work / "mock.jsonl"
        self.log.unlink(missing_ok=True)
        self.process = subprocess.Popen([str(work / "mock.exe"), "-listen", f"127.0.0.1:{PORT}", "-releases", str(work / "releases"),
                                         "-log", str(self.log), "-timeout", "10m", *options],
                                        stdout=subprocess.DEVNULL, stderr=subprocess.DEVNULL, creationflags=NO_WINDOW)

    def __enter__(self):
        for _ in range(100):
            try:
                socket.create_connection(("127.0.0.1", PORT), 0.2).close()
                return self
            except OSError:
                time.sleep(0.05)
        raise SystemExit("the release mock did not start")

    def __exit__(self, *_):
        self.process.kill()
        self.process.wait()

    def sent(self):
        """Bytes sent of the releases' assets."""
        lines = self.log.read_text().splitlines() if self.log.exists() else []
        entries = [json.loads(line) for line in lines]
        return sum(entry["bytes"] for entry in entries if "/storage/" in entry["path"] and "assets.txt" not in entry["path"])


class Suite:
    def __init__(self, options, work):
        self.work, self.tool, self.updater = work, options.tool.resolve(), options.updater.resolve()
        self.only, self.game, self.out = options.only, work / "game", work / "update.zip"
        source = work / "stub"
        source.mkdir()
        (source / "main.go").write_text(STUB)
        for folder, target in ((ROOT / "tools/qa/release-mock", "mock.exe"), (source, "stub.exe")):
            arguments = ["go", "build", "-trimpath", "-ldflags", "-s -w", "-o", str(work / target)]
            subprocess.run(arguments + (["main.go"] if folder == source else ["."]), cwd=folder, check=True, creationflags=NO_WINDOW)
        self.releases = made_releases(work, self.tool, (work / "stub.exe").read_bytes(), self.updater.read_bytes())
        for version, base, older in (("1.0.1", None, []), ("1.0.2", "1.0.1", ["1.0.1"]), ("1.0.3", "1.0.2", ["1.0.2", "1.0.1"])):
            make_pack(work, self.tool, version, base, older)
            list_assets(work, version, "zip", "pack")

    def client(self, installed, target="1.0.3", *, wait=True):
        arguments = [str(item) for item in (self.tool, "--update", f"http://127.0.0.1:{PORT}/o/r/releases/download", target,
                                            installed, self.game, self.work / "cache", self.out)]
        process = subprocess.Popen(arguments, stdout=subprocess.PIPE, stderr=subprocess.STDOUT, text=True, creationflags=NO_WINDOW)
        if not wait:
            return process
        output = process.communicate(timeout=180)[0]
        self.output = " | ".join(output.split("\n")).strip(" |")
        return process.returncode

    def makes(self, target="1.0.3"):
        """Whether the archive written gives the target: what it carries, and what it leaves where it is."""
        wanted = self.releases[target]
        with zipfile.ZipFile(self.out) as archive:
            names = {name for name in archive.namelist() if not name.endswith("/")} - {"update-manifest.txt"}
            for name, data in wanted.items():
                held = archive.read(name) if name in names else (self.game / name).read_bytes()
                if held != data:
                    return False
            return names <= wanted.keys()

    def update(self, archive, version="1.0.3"):
        """Starts the real updater on the archive the way the game does."""
        cache = self.game / ".dead-air-x64/update-cache" / version
        shutil.rmtree(cache, ignore_errors=True)
        cache.mkdir(parents=True)
        staged = cache / f"Dead-Air-Refined-{version}-Update_Delta.zip"
        shutil.copyfile(archive, staged)
        shutil.copyfile(self.updater, cache / "ApplyUpdate.exe")
        return self.start(cache, "--game-dir", self.game, "--archive", staged, "--version", version,
                          "--digest", "sha256:" + sha256(staged.read_bytes()))

    def start(self, cache, *arguments):
        restart = cache / "restart-command.bin"
        restart.write_bytes(f"{os.environ['ComSpec']} /c exit\0".encode("utf-16-le"))
        gone = subprocess.Popen([os.environ["ComSpec"], "/c", "exit"], creationflags=NO_WINDOW)
        gone.wait()
        return Hidden([cache / "ApplyUpdate.exe", *arguments, "--wait-pid", gone.pid, "--restart-command", restart])

    def run(self, name, installed, case, *mock_options, held=None):
        if self.only and self.only not in name:
            return
        print(name, flush=True)
        self.out.unlink(missing_ok=True)
        shutil.rmtree(self.work / "cache", ignore_errors=True)
        install(self.game, installed, held or self.releases[installed])
        with Mock(self.work, *mock_options) as mock:
            case(mock)

    def settled(self, cache="1.0.3"):
        """The updater's last stage removes its cache on its own time."""
        for _ in range(100):
            if not (self.game / ".dead-air-x64/update-cache" / cache).exists():
                return True
            time.sleep(0.1)
        return False


def main():
    parser = argparse.ArgumentParser(description=__doc__.splitlines()[0])
    parser.add_argument("--tool", type=Path, default=ROOT / "bin/x64/Dev/GrizzlyDelta.exe")
    parser.add_argument("--updater", type=Path, default=ROOT / "build/installer/DeadAirUpdater.exe")
    parser.add_argument("--work", type=Path)
    parser.add_argument("--only", default="")
    options = parser.parse_args()
    if options.work:
        options.work.mkdir(parents=True, exist_ok=True)
    folder = Path(tempfile.mkdtemp(prefix="update-pack-qa-", dir=options.work)).resolve()
    try:
        cases(Suite(options, folder))
    finally:
        # What the updater started last may still stand in the folder.
        for _ in range(20):
            shutil.rmtree(folder, ignore_errors=True)
            if not folder.exists():
                break
            time.sleep(0.25)
    print(f"{failures} check(s) failed" if failures else "all checks passed")
    return 1 if failures else 0


def cases(suite):
    archive = asset(suite.work, "1.0.3", "zip").stat().st_size

    def made(limit, words):
        def case(mock):
            code = suite.client(suite.installed)
            check(code == 0 and suite.makes(), f"the files come out right: {suite.output}")
            check(mock.sent() < limit, f"{mock.sent()} bytes sent, less than {limit}")
            for word in words:
                check(word in suite.output, f"by the expected way: {word}")
        return case

    suite.installed = "1.0.2"
    suite.run("one version behind", "1.0.2", made(40_000, ["game.exe (patch", "xtra.xdb0 (patch"]))
    suite.run("two versions behind: a chain of patches", "1.0.1", made(60_000, ["game.exe (2 patches", "second.txt (whole"]))

    changed = suite.releases["1.0.2"] | {"database/xtra.xdb0": edited(suite.releases["1.0.2"]["database/xtra.xdb0"], 9, 3, 900_000)}
    suite.run("a file nobody published: its chunks", "1.0.2", made(180_000, ["xtra.xdb0 (chunks"]), held=changed)

    suite.run("a lost connection", "1.0.2", made(40_000, []), "-drop-after", "9000")
    suite.run("an address that expires", "1.0.2", made(40_000, []), "-expire-after", "2")

    def without(name, extensions, limit):
        kept = asset(suite.work, name, "pack")
        away = suite.work / "away.pack"
        kept.rename(away)
        list_assets(suite.work, "1.0.3", *extensions)
        try:
            suite.run(f"without the pack of {name}", "1.0.1", made(limit, []))
        finally:
            away.rename(kept)
            list_assets(suite.work, "1.0.3", "zip", "pack")

    without("1.0.3", ["zip"], archive)
    without("1.0.2", ["zip", "pack"], archive)

    def damaged(mock):
        code = suite.client("1.0.2")
        check(code == 0 and suite.makes(), f"the archive's records take over: {suite.output}")

    pack = asset(suite.work, "1.0.3", "pack")
    good = pack.read_bytes()
    pack.write_bytes(good[:3000] + bytes(byte ^ 0x5A for byte in good[3000:]))
    suite.run("a damaged pack", "1.0.2", damaged)
    pack.write_bytes(good)

    def whole(mock):
        code = suite.client("1.0.2")
        check(code == 0 and suite.out.read_bytes() == asset(suite.work, "1.0.3", "zip").read_bytes(),
              f"a server without ranges gives the whole archive: {suite.output}")

    suite.run("no ranges", "1.0.2", whole, "-norange")

    def killed(mock):
        def kept():
            lines = [line.split() for path in (suite.work / "cache").rglob("*.ranges") for line in path.read_text().splitlines()]
            return sum(int(words[1]) for words in lines if len(words) == 3)

        process = suite.client("1.0.1", wait=False)
        while kept() < 1_200_000 and process.poll() is None:
            time.sleep(0.02)
        check(process.poll() is None, "the client is stopped in the middle")
        process.kill()
        process.communicate()
        before = kept()
        code = suite.client("1.0.1")
        check(code == 0 and suite.makes(), f"the next run ends it: {suite.output}")
        words = suite.output.split(" byte(s) to fetch")[0].split()
        check(int(words[-1]) < archive - before, f"and goes on from the {before} bytes that were there")

    nothing = {name: suite.releases["1.0.1"][name] for name in (MAINTENANCE, "same.txt")}
    suite.run("the game closed during the download", "1.0.1", killed, "-throttle", "1500000", held=nothing)

    target = suite.releases["1.0.3"]

    def applied(mock):
        check(suite.client("1.0.1") == 0, "the archive is made")
        check(suite.update(suite.out).wait(60) == 0, "the updater applies it")
        check(suite.settled(), "the cache is gone")
        check(tree(suite.game) == target, "the installation is the release, byte for byte")
        check(not (suite.game / "old").exists(), "with the dropped file its empty folders went")
        check(not list((suite.game / ".dead-air-x64/backups").glob("*")), "no snapshot is left")

    suite.run("the update applied", "1.0.1", applied)

    def cut_off(mock):
        check(suite.client("1.0.1") == 0, "the archive is made")
        hold, reached = suite.work / "hold", suite.work / "hold.reached"
        hold.touch()
        process = suite.update(suite.out)
        for _ in range(300):
            if reached.exists():
                break
            time.sleep(0.05)
        process.kill()
        subprocess.run(["taskkill", "/f", "/im", "Dead-Air-Refined-Maintenance.exe"], capture_output=True, creationflags=NO_WINDOW)
        hold.unlink()
        reached.unlink(missing_ok=True)
        check((suite.game / ".dead-air-x64/update-journal.txt").exists(), "the journal says the update was cut off")
        check(tree(suite.game) != suite.releases["1.0.1"], "the installation is of two versions")
        (suite.game / "changed.txt").unlink()

        cache = suite.game / ".dead-air-x64/update-cache/recovery"
        cache.mkdir(parents=True, exist_ok=True)
        shutil.copyfile(suite.updater, cache / "ApplyUpdate.exe")
        check(suite.start(cache, "--recover", "--game-dir", suite.game).wait(60) == 0, "the updater recovers it")
        check(suite.settled("recovery"), "the cache is gone")
        check(tree(suite.game) == suite.releases["1.0.1"], "the installation is the version before, byte for byte")
        check(not (suite.game / ".dead-air-x64/update-journal.txt").exists(), "the journal is gone")

    suite.run("the update cut off", "1.0.1", cut_off)

    def refused(mock):
        check(suite.client("1.0.1") == 0, "the archive is made")
        # Python opens a file so that nobody may delete or replace it. The updater tries for five
        # seconds, puts everything back and says so in its message box, which is where it is ended.
        with open(suite.game / "game.exe", "rb"):
            check(suite.update(suite.out).wait(12) is None, "a file in use stops the update")
        check(tree(suite.game) == suite.releases["1.0.1"], "the installation is the version before, byte for byte")

    suite.run("a file in use", "1.0.1", refused)


if __name__ == "__main__":
    sys.exit(main())
