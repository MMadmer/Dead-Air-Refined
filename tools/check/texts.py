# Copyright (c) 2026 Grizzly
# Released under the MIT licence, see License.txt
"""The texts of the repository say the same in every language of theirs (docs/dead-air/LOCALIZATION.md).

    python tools/check/texts.py

The overlay and every folder of addons keep their languages in configs/text/<folder>, each with a language.ltx. A name one
language has the others have too, with the same marks: the values of a format in the same order (%s), the colours (%c[...])
and the keys ($$ACTION_x$$). No name stands twice in the files of one owner. No code and no script names a language: it is
what src/xrLocalization/Languages.cpp and the descriptions tell.
"""
import collections
import re
import sys
import xml.etree.ElementTree as ET
from pathlib import Path

ROOT = Path(__file__).resolve().parents[2]
OVERLAY = ROOT / "packaging/dead-air-x64/compatibility/gamedata"
# The original game is written in it, and its texts are not in the repository: the overlay translates some of them, and
# corrects others in files that are not called after the project.
OF_THE_GAME = "rus"
OWN = re.compile(r"(st_)?dead_air_x64")
VALUES = re.compile(r"%[-+0#]*\d*(?:\.\d+)?(?:ll)?[diufgsxX]")
SIGNS = re.compile(r"%c\[[^\]]*\]|\$\$\w+\$\$")
KEYS = {"name", "code", "code_page", "base", "font_prefix", "font", "keyboard"}
# The one place of the program that knows languages by name, and what is no part of it.
KNOWS_LANGUAGES = ("src/xrLocalization/", "src/tests/")
CODE = [("src", ("*.cpp", "*.h", "*.hpp"), r"//.*"), ("packaging/dead-air-x64/compatibility/gamedata/scripts", ("*.script",), r"--.*")]

faults = []


def fault(path, words):
    faults.append(f"{path.relative_to(ROOT).as_posix()}: {words}")


def strings(path):
    raw = path.read_bytes()
    declared = re.search(rb'encoding="([^"]+)"', raw[:120])
    try:
        text = raw.decode(declared[1].decode() if declared else "utf-8")
        root = ET.fromstring(re.sub(r"<\?xml.*?\?>", "", text, count=1).lstrip("\ufeff"))
    except (UnicodeDecodeError, ET.ParseError) as error:
        fault(path, error)
        return []
    return [(string.get("id"), string.findtext("text") or "") for string in root.iter("string")]


def described(folder):
    path = folder / "language.ltx"
    if not path.is_file():
        fault(folder, "there is no language.ltx")
        return
    lines = [line.strip() for line in path.read_text("utf-8").splitlines()]
    said = dict(re.split(r"\s*=\s*", line, maxsplit=1) for line in lines if "=" in line and not line.startswith(";"))
    if "[language]" not in lines or not {"name", "code"} <= said.keys() or not said.keys() <= KEYS:
        fault(path, "a description is a section [language] with name, code and what else of " + ", ".join(sorted(KEYS)))


def compare(texts, whole):
    """whole: nothing lies under these texts."""
    known = {}
    for folder in sorted(path for path in texts.iterdir() if path.is_dir() and any(path.glob("*.xml"))):
        names = known[folder] = {}
        for path in sorted(folder.glob("*.xml")):
            for name, text in strings(path):
                if name in names and OWN.match(path.name) and OWN.match(names[name][0].name):
                    fault(path, f"{name} is in {names[name][0].name} as well")
                names[name] = path, text
    for mine, names in known.items():
        for other, theirs in known.items():
            if mine == other:
                continue
            for name, (path, text) in names.items():
                if name in theirs:
                    ours, foreign = ([VALUES.findall(one), collections.Counter(SIGNS.findall(one))] for one in (text, theirs[name][1]))
                    if ours != foreign and mine < other:
                        fault(path, f"{name} has other marks in {other.name}")
                elif whole or (OWN.match(path.name) and other.name != OF_THE_GAME):
                    fault(path, f"{name} has no text in {other.name}")
    return known


def names_of_languages(folders):
    named = re.compile("[\"'](" + "|".join(sorted(folders)) + ")[\"']")
    for root, masks, comment in CODE:
        for path in sorted(found for mask in masks for found in (ROOT / root).rglob(mask)):
            if path.relative_to(ROOT).as_posix().startswith(KNOWS_LANGUAGES):
                continue
            for number, line in enumerate(path.read_bytes().decode("cp1251", "replace").splitlines(), 1):
                if found := named.search(re.sub(comment, "", line)):
                    fault(path, f"{number}: names the language {found[1]}")


languages = set()
for texts in [OVERLAY / "configs/text", *sorted(ROOT.glob("addons/*/gamedata/configs/text"))]:
    languages |= {folder.name for folder in compare(texts, whole=texts.parents[1] != OVERLAY)}
for language in sorted(languages):
    described(OVERLAY / "configs/text" / language)
names_of_languages(languages)
print("\n".join(faults) or "the texts agree in " + ", ".join(sorted(languages)))
sys.exit(bool(faults))
