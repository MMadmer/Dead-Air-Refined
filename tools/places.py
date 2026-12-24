# Copyright (c) 2026 Grizzly
# Released under the MIT licence, see License.txt
"""Where things lie on this machine: the game, the stand, the unpacked archives, the programs that are no part of the
repository.

    python tools/places.py              every place: what it is, where it is here, whether it is there
    python tools/places.py rig          one path alone; more words are folders below it (runs stand qa)
    python tools/places.py --json rig   the same as JSON, which a console of any code page hands on unharmed

tools/places.json says what the places are and where they are found. tools/local.json, which git ignores, says where they are
on a machine that keeps them elsewhere: {"game": "E:/Dead Air"}. A worktree without one of its own reads the main
checkout's. The game is the nearest folder above the repository that holds one.

A script of Python calls find(), a script of PowerShell tools/place.ps1. Exit code 1 when this machine does not say.
"""
import functools
import getpass
import json
import os
import re
import sys
import tempfile
from pathlib import Path

ROOT = Path(__file__).resolve().parents[1]
LOCAL = Path("tools/local.json")


class Unknown(Exception):
    pass


def main_checkout():
    """The checkout this one is a worktree of, or this one."""
    link = ROOT / ".git"
    if link.is_file():
        folder = Path(link.read_text("utf-8").removeprefix("gitdir:").strip())
        if folder.parent.name == "worktrees":
            return folder.parents[2]
    return ROOT


@functools.lru_cache(None)
def told():
    path = next((root / LOCAL for root in (ROOT, main_checkout()) if (root / LOCAL).is_file()), None)
    if not path:
        return {}
    says = json.loads(path.read_text("utf-8"))
    if strange := says.keys() - names().keys():
        raise Unknown(f"{path}: no place is called {', '.join(sorted(strange))} (tools/places.json)")
    return says


@functools.lru_cache(None)
def names():
    return json.loads((ROOT / "tools/places.json").read_text("utf-8"))


def is_game(folder):
    return (folder / "database").is_dir() and (folder / "fsgame.ltx").is_file()


@functools.lru_cache(None)
def place(name):
    if name not in names():
        raise Unknown(f"no place is called {name}; there are {', '.join(names())}")
    if name in told():
        return Path(told()[name])
    where = names()[name][1]
    if name == "game":
        where = next((str(folder) for folder in ROOT.parents if is_game(folder)), None)
    if not where:
        raise Unknown(f"this machine does not say where {name} is ({names()[name][0]}): {{\"{name}\": \"<path>\"}} in {ROOT / LOCAL}")
    if "{game}" in where:
        where = where.replace("{game}", str(place("game")))
    # As the engine writes the name into its files (SanitizeString, src/xrCore/xrCore.cpp).
    user = re.sub(r"[\\/,.]", "_", getpass.getuser())
    return Path(where.replace("{repo}", str(ROOT)).replace("{temp}", tempfile.gettempdir()).replace("{user}", user))


def find(name, *below):
    """The path of a place, or of what lies below it. Unknown when nobody said where it is."""
    # Not resolve(): a clone of the game may be a link, and what is told is what is used.
    return Path(os.path.normpath(place(name).joinpath(*below)))


def known(name, *below):
    """find(), or None where this machine does not say or nothing is there."""
    try:
        path = find(name, *below)
    except Unknown:
        return None
    return path if path.exists() else None


def main():
    try:
        words = sys.argv[1:]
        json_asked = words[:1] == ["--json"]
        words = words[json_asked:]
        if words or json_asked:
            if not words or words[0].startswith("-"):
                sys.exit(__doc__)
            path = str(find(*words))
            print(json.dumps(path) if json_asked else path)
            return 0
        for name, (what, _) in names().items():
            try:
                path = find(name)
                print(f"{name:14}{'not there: ' if path.is_absolute() and not path.exists() else ''}{path}\n{'':14}{what}")
            except Unknown as why:
                print(f"{name:14}{why}")
        return 0
    except Unknown as why:
        print(why, file=sys.stderr)
        return 1


if __name__ == "__main__":
    sys.exit(main())
