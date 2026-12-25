# Copyright (c) 2026 Grizzly
# Released under the MIT licence, see License.txt
"""The update of the game on Linux from the offer to the new version, through the real game and the real setup
(docs/dead-air/AUTO_UPDATE.md, "On Linux").

  python3 tools/qa/test_linux_update.py --programs <bin/Release> --game <an installation> --mock <release-mock built for Linux>

Run on Linux. It makes an installation out of the programs and the archives of another one, which are linked and never
written, and a release of the next version with a file changed, one added and one dropped. The game, started with -qa_update
-qa_update_auto under a display of its own, has to find the release, fetch what differs, end into the setup and come back as
the release's files. Then the setup alone is given an update that was cut off, a version that asks for a library the system
lacks, and an archive that is not the one it was told of. The game of the first part takes about a minute.
"""
import argparse
import hashlib
import json
import os
import re
import shutil
import subprocess
import sys
import tempfile
import time
import zipfile
from pathlib import Path

ROOT = Path(__file__).resolve().parents[2]
PROGRAMS = ("xrEngine", "libxrVoxel.so", "libdxcompiler.so", "dead-air-setup")
META = ".dead-air-x64"
PORT = 8793
failures = []


def check(said, holds, detail=""):
    print(f"  {'ok  ' if holds else 'FAIL'} {said} {'' if holds else detail}".rstrip())
    if not holds:
        failures.append(said)


def digest(data):
    return hashlib.sha256(data if isinstance(data, bytes) else data.read_bytes()).hexdigest()


def lay(root, files):
    for name, data in files.items():
        (root / name).parent.mkdir(parents=True, exist_ok=True)
        if isinstance(data, bytes):
            (root / name).write_bytes(data)
        else:
            shutil.copy2(data, root / name)


def write_release(archive, version, files):
    """`files` with the list of them and the manifest; what it holds is returned."""
    files = files | {f"{META}/port-version.txt": f"{version}\n".encode()}
    files[f"{META}/linux-files.txt"] = "".join(f"{name}\n" for name in sorted([*files, f"{META}/linux-files.txt"])).encode()
    rows = "".join(f"{digest(data)}\t{len(data) if isinstance(data, bytes) else data.stat().st_size}\t{name}\n" for name, data in sorted(files.items()))
    archive.parent.mkdir(parents=True, exist_ok=True)
    with zipfile.ZipFile(archive, "w", zipfile.ZIP_DEFLATED, compresslevel=1) as made:
        for name, data in files.items():
            made.writestr(name, data if isinstance(data, bytes) else data.read_bytes())
        made.writestr("update-manifest.txt", f"schema=dead-air-refined.update/1\nversion={version}\n{rows}")
    return files


def holds(root, files):
    return [name for name, data in files.items() if not (root / name).is_file() or digest(root / name) != digest(data)]


def ended(start, seconds):
    """Waits until `start()` is true."""
    until = time.monotonic() + seconds
    while time.monotonic() < until:
        if start():
            return True
        time.sleep(0.5)
    return False


def running(root):
    found = []
    for process in Path("/proc").glob("[0-9]*"):
        try:
            if os.readlink(process / "exe").startswith(f"{root}/"):
                found.append(int(process.name))
        except OSError:
            pass
    return found


# ---- the game ----------------------------------------------------------------------------------------------------------------

def through_the_game(options, work, now, following):
    rig, game = work / "rig", options.game
    common = {name: options.programs / name for name in PROGRAMS} | {
        f"{META}/content-manifest.txt": game / META / "content-manifest.txt"}
    held = write_release(work / "now.zip", now, common | {"qa-changed.txt": b"before\n", "qa-dropped/file.txt": b"old\n"})
    lay(rig, held)
    lay(rig, {"fsgame.ltx": game / "fsgame.ltx", f"{META}/content-state.txt": game / META / "content-state.txt",
              "appdata/user.ltx": game / "appdata/user.ltx"})
    (rig / "database").mkdir()
    for entry in (game / "database").iterdir():
        (rig / "database" / entry.name).symlink_to(entry)

    release = work / "releases" / following
    archive = release / f"Dead-Air-Refined-{following}-Linux-Update.zip"
    wanted = write_release(archive, following, common | {"qa-changed.txt": b"after\n", "qa-added.txt": b"new\n"})
    lay(release, {f"Dead-Air-Refined-{following}-content-manifest.txt": game / META / "content-manifest.txt",
                  "body.md": "## EN\n\n## Changes\n\n* A test.\n\n## RU\n\n## Изменения\n\n* Проверка.\n".encode()})

    log = work / "mock.jsonl"
    mock = subprocess.Popen([options.mock, "-listen", f"127.0.0.1:{PORT}", "-releases", work / "releases", "-log", log, "-timeout", "10m"])
    started = subprocess.Popen(
        ["xvfb-run", "-a", "-s", "-screen 0 1280x720x24", rig / "xrEngine", "-qa_update", "-qa_update_auto", "-silent_error_mode",
         "-force_flushlog", "-always_active"], cwd=rig, start_new_session=True,
        env=os.environ | {"DAR_QA_UPDATE_API": f"http://127.0.0.1:{PORT}/repos/MMadmer/Dead-Air-Refined/releases?per_page=30",
                          "GRIZZLY_UNATTENDED": "1", "SDL_AUDIODRIVER": "dummy", "ALSOFT_DRIVERS": "null"})
    try:
        landed = ended(lambda: (rig / "qa-added.txt").is_file() and not (rig / META / "update-cache").exists(), options.seconds)
        check("the update landed", landed)
        check("the game came back", landed and ended(lambda: running(rig), 20))
    finally:
        mock.terminate()
        for process in running(rig):
            os.kill(process, 9)
        started.wait()
    check("every file is the release's", not (wrong := holds(rig, wanted)), wrong)
    check("the dropped file is gone with its folder", not (rig / "qa-dropped").exists())
    check("nothing of the update is left", not (rig / META / "update-journal.txt").exists() and not any((rig / META / "backups").glob("*")))
    served = sum(entry.get("bytes", 0) for entry in map(json.loads, log.read_text().splitlines()) if entry["path"].endswith("Update.zip"))
    check("only what differs was fetched", 0 < served < archive.stat().st_size / 50, f"{served} of {archive.stat().st_size}")
    for path in sorted((rig / "appdata/logs").glob("*.log"))[:1]:
        for line in path.read_text("cp1251", "replace").splitlines():
            if "* Update" in line:
                print("  log:", line)


# ---- the setup alone ---------------------------------------------------------------------------------------------------------

def program(tail=b""):
    """A program of the system in the place of the game: it makes the file its argument names."""
    return Path("/usr/bin/touch").read_bytes() + tail


def asks_for(library, work):
    """A program that needs a library no system has."""
    (work / "lib.c").write_text("int absent(void) { return 0; }\n")
    (work / "main.c").write_text("int absent(void); int main(void) { return absent(); }\n")
    subprocess.run(["clang-21", "-shared", "-o", f"{work}/{library}", work / "lib.c"], check=True)
    subprocess.run(["clang-21", "-o", work / "needy", work / "main.c", f"-L{work}", f"-l:{library}"], check=True)
    os.remove(work / library)
    return (work / "needy").read_bytes()


def through_the_setup(options, work):
    setup = options.programs / "dead-air-setup"
    base = {"dead-air-setup": setup, "gamedata/kept.lua": b"same"}

    def installed(name):
        root = work / name
        held = write_release(work / f"{name}-1.0.0.zip", "1.0.0", base | {"xrEngine": program(), "gamedata/old.lua": b"old"})
        lay(root, held)
        for file in ("xrEngine", "dead-air-setup"):
            (root / file).chmod(0o755)
        return root, held

    def run(root, files=None, *words, digest_of=None):
        cache = root / META / "update-cache" / ("1.0.1" if files else "recovery")
        cache.mkdir(parents=True, exist_ok=True)
        shutil.copy2(setup, cache / "apply-update")
        (cache / "restart-command.bin").write_bytes(b"./xrEngine\0started\0\0")
        if files:
            archive = cache / "Dead-Air-Refined-1.0.1-Update_Delta.zip"
            files = write_release(archive, "1.0.1", files)
            words = ["--archive", archive, "--version", "1.0.1", "--digest", f"sha256:{digest_of or digest(archive)}", "--content-commit"]
        over = subprocess.Popen(["true"])
        over.wait()
        done = subprocess.run([cache / "apply-update", *words, "--game-dir", root, "--wait-pid", str(over.pid), "--restart-command",
                               cache / "restart-command.bin"], capture_output=True, text=True, env=os.environ | {"GRIZZLY_UNATTENDED": "1", "LC_ALL": "C.UTF-8"})
        return done.returncode, done.stderr, files

    root, _ = installed("whole")
    code, _, files = run(root, base | {"xrEngine": program(b"new"), "gamedata/new.lua": b"new"})
    check("the setup puts an update in place", code == 0 and not holds(root, files) and not (root / "gamedata/old.lua").exists(), code)
    check("and starts the game by its words", ended((root / "started").exists, 5) and not (root / META / "update-cache").exists())
    check("a program may be started", os.access(root / "xrEngine", os.X_OK) and not os.access(root / "gamedata/new.lua", os.X_OK))

    root, held = installed("needy-game")
    code, said, _ = run(root, base | {"xrEngine": asks_for("libabsent.so.1", work)})
    check("a version that would not start is taken back", code == 29 and not holds(root, held) and "libabsent.so.1" in said, (code, said))

    root, held = installed("wrong")
    code, said, _ = run(root, base | {"xrEngine": program(b"new")}, digest_of="0" * 64)
    check("an archive with another hash changes nothing", code == 11 and not holds(root, held) and "11" in said, (code, said))

    root, held = installed("cut")
    kept = root / META / "backups/2026-12-25_10-00-00_1.0.0"
    lay(kept / "files", held)
    (kept / "files/xrEngine").chmod(0o755)
    scope = [*held, "gamedata/new.lua"]
    lay(kept, {"present-files.txt": "".join(f"{name}\r\n" for name in held).encode(), "restore-scope.txt": "".join(f"{name}\r\n" for name in scope).encode(),
               "complete.txt": f"present {len(held)}, scope {len(scope)}".encode()})
    lay(root, {"xrEngine": b"half", "gamedata/new.lua": b"new", f"{META}/update-journal.txt": kept.name.encode()})
    code, said, _ = run(root, None, "--recover")
    check("an update that was cut off is put back", code == 0 and not holds(root, held) and not (root / "gamedata/new.lua").exists() and
          ended((root / "started").exists, 5) and not kept.exists(), (code, said))


def main():
    parser = argparse.ArgumentParser(description=__doc__, formatter_class=argparse.RawDescriptionHelpFormatter)
    parser.add_argument("--programs", type=Path, required=True)
    parser.add_argument("--game", type=Path)
    parser.add_argument("--mock", type=Path)
    parser.add_argument("--seconds", type=int, default=240)
    options = parser.parse_args()
    now = re.search(r'(?m)^#define\s+DAR_VERSION_STRING\s+"(\d+\.\d+\.)(\d+)"', (ROOT / "src/xrCore/ProductVersion.h").read_text("utf-8"))
    with tempfile.TemporaryDirectory(prefix="dar-update-") as folder:
        work = Path(folder)
        through_the_setup(options, work)
        if options.game and options.mock:
            through_the_game(options, work, now[1] + now[2], f"{now[1]}{int(now[2]) + 1}")
    print("the update on Linux", f"failed: {len(failures)}" if failures else "passed")
    return bool(failures)


if __name__ == "__main__":
    sys.exit(main())
