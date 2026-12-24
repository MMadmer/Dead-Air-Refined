# Copyright (c) 2026 Grizzly
# Released under the MIT licence, see License.txt
"""The files of Dead Air itself, which an installation into an empty folder downloads (docs/dead-air/CONTENT_BUNDLES.md,
"The game itself").

    python tools/package/game_files.py list <folder of Dead Air 0.98b>             packaging/dead-air-x64/content/game-files.txt
    python tools/package/game_files.py pack <folder of Dead Air 0.98b> <cache>     the assets: every file, its chunk map and pack
    python tools/package/game_files.py publish <cache> [--go]                      what is not there yet, into the assets repository

The folder is only read. The files are published byte for byte under the names they have in the game: every mod and every save
of Dead Air counts on them. The game does not change, so its release is made once; a published asset is never replaced.
"""
import argparse
import hashlib
import json
import shutil
import subprocess
import sys
from pathlib import Path

ROOT = Path(__file__).resolve().parents[2]
LIST = ROOT / "packaging" / "dead-air-x64" / "content" / "game-files.txt"
REPOSITORY = "MMadmer/Dead-Air-Refined_Assets"
GAME, RELEASE = "0.98b", "game-0.98b"
# What the game is made of beside its archives. Its programs are not among it: this mod has its own.
BESIDE = ("fsgame.ltx", "credits.txt")


def digest(path):
    total = hashlib.sha256()
    with open(path, "rb") as file:
        while block := file.read(1 << 20):
            total.update(block)
    return total.hexdigest()


def rows(options):
    text = options.list.read_text("utf-8").split("[files]\n", 1)[1]
    return [(sha256, int(size), place) for sha256, size, place in (line.split("\t") for line in text.splitlines() if line)]


def make_list(options):
    places = sorted(f"database/{path.name}" for path in (options.game / "database").glob("*.xdb[0-9]"))
    # An archive of this mod or of another one in that folder is no file of the game.
    foreign = [place for place in places if place.startswith("database/xtra_")]
    if foreign or len(places) != 14:
        raise SystemExit(f"{options.game} is no untouched Dead Air 0.98b: {len(places)} archives, {', '.join(foreign) or 'none of a mod'}")
    lines = [f"{digest(options.game / place)}\t{(options.game / place).stat().st_size}\t{place}" for place in (*places, *BESIDE)]
    text = "\n".join((f"schema=dead-air-refined.game/1\ngame={GAME}\nrelease={RELEASE}\n[files]", *lines)) + "\n"
    options.list.write_text(text, "utf-8", newline="\n")
    print(f"{options.list}: {len(lines)} files, {sum(size for _, size, _ in rows(options))} bytes")


def pack(options):
    options.cache.mkdir(parents=True, exist_ok=True)
    names = []
    for sha256, size, place in rows(options):
        name = place.rsplit("/", 1)[-1]
        target = options.cache / name
        if not target.exists() or target.stat().st_size != size:
            shutil.copyfile(options.game / place, target)
        if digest(target) != sha256:
            raise SystemExit(f"{target} is not the file the list names")
        chunks = target.with_name(name + ".chunks")
        if not chunks.exists():
            subprocess.run([options.tool, "--chunk-map", target, chunks], check=True, stdout=subprocess.DEVNULL)
        names.append(name)
    packer = Path(__file__).with_name("update_pack.py")
    subprocess.run([sys.executable, packer, "--tool", options.tool, "bundle", *names, "--cache", options.cache], check=True)


def publish(options):
    wanted = {}
    for sha256, size, place in rows(options):
        name = place.rsplit("/", 1)[-1]
        if digest(options.cache / name) != sha256:
            raise SystemExit(f"{options.cache / name} is not the file the list names")
        for asset in (name, name + ".chunks", name + ".pack"):
            wanted[asset] = (options.cache / asset).stat().st_size
    view = subprocess.run(["gh", "release", "view", RELEASE, "--repo", REPOSITORY, "--json", "assets"], capture_output=True, text=True)
    there = {asset["name"]: asset["size"] for asset in json.loads(view.stdout)["assets"]} if not view.returncode else {}
    wrong = [name for name, size in there.items() if wanted.get(name, size) != size]
    if wrong:
        raise SystemExit(f"published with other bytes, and a published asset is never replaced: {', '.join(wrong)}")
    missing = {name: size for name, size in wanted.items() if name not in there}
    print(f"{RELEASE}: {len(there)} assets there, {len(missing)} to upload, {sum(missing.values()) / 2**30:.2f} GB")
    if not options.go:
        return
    if view.returncode:
        subprocess.run(["gh", "release", "create", RELEASE, "--repo", REPOSITORY, "--title", f"Dead Air {GAME}", "--latest=false",
                        "--notes", f"The files of Dead Air {GAME}, byte for byte. The installer of Dead Air: Refined takes them from here."], check=True)
    for name in missing:
        print(f"  {name}")
        subprocess.run(["gh", "release", "upload", RELEASE, options.cache / name, "--repo", REPOSITORY], check=True)


def main():
    parser = argparse.ArgumentParser(description=__doc__, formatter_class=argparse.RawDescriptionHelpFormatter)
    parser.add_argument("--list", type=Path, default=LIST, help="another list than the release's own")
    modes = parser.add_subparsers(required=True)
    mode = modes.add_parser("list")
    mode.add_argument("game", type=Path)
    mode.set_defaults(run=make_list)
    mode = modes.add_parser("pack")
    mode.add_argument("game", type=Path)
    mode.add_argument("cache", type=Path)
    mode.add_argument("--tool", type=Path, default=ROOT / "bin" / "x64" / "Release" / "GrizzlyDelta.exe", help="GrizzlyDelta.exe")
    mode.set_defaults(run=pack)
    mode = modes.add_parser("publish")
    mode.add_argument("cache", type=Path)
    mode.add_argument("--go", action="store_true", help="upload; without it only what would be uploaded is said")
    mode.set_defaults(run=publish)
    options = parser.parse_args()
    options.run(options)


if __name__ == "__main__":
    main()
