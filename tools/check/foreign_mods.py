# Copyright (c) 2026 Grizzly
# Released under the MIT licence, see License.txt
"""The code names no mod of somebody else: neither the engine, nor the scripts of the overlay, nor the generators of the layouts.

  python tools/check/foreign_mods.py      the lines that name one; exit code 1 when there are any

What the game has to know of a certain mod stands in its data, where another mod may write the same of itself
(docs/dead-air/MODDING.md). foreign_mods.txt has the words, one regular expression per line.
"""
import pathlib
import re
import sys

REPO = pathlib.Path(__file__).resolve().parents[2]
WORDS = REPO / "tools/check/foreign_mods.txt"
SCRIPTS = "packaging/dead-air-x64/compatibility/gamedata/scripts"
SHADERS = "packaging/dead-air-x64/compatibility/gamedata/shaders"
CODE = {
    "src": {".cpp", ".h", ".inl", ".hpp", ".c"},
    SCRIPTS: {".script"},
    SHADERS: {".vs", ".ps", ".cs", ".h", ".s"},
    "tools/ui": {".py"},
}


def main():
    words = [line.strip() for line in WORDS.read_text("utf-8").splitlines() if line.strip() and not line.startswith("#")]
    name = re.compile("|".join(f"(?:{word})" for word in words), re.IGNORECASE)
    files = wrong = 0
    for folder, kinds in CODE.items():
        for path in sorted((REPO / folder).rglob("*")):
            if path.suffix.lower() not in kinds or not path.is_file():
                continue
            files += 1
            for number, line in enumerate(path.read_bytes().decode("utf-8", "replace").splitlines(), 1):
                if name.search(line):
                    wrong += 1
                    print(f"{path.relative_to(REPO).as_posix()}:{number}: names a mod: {line.strip()[:120]}")
    print(f"{files} files, {wrong} lines name a mod of somebody else")
    return 1 if wrong else 0


if __name__ == "__main__":
    sys.exit(main())
