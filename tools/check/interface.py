# Copyright (c) 2026 Grizzly
# Released under the MIT licence, see License.txt
"""The layouts, the theme and the texts of the interface agree with one another.

    python tools/check/interface.py

A layout and its pair for the wide screen hold the same nodes; every look and every named colour a layout, a script or a
source asks for is in the theme; every Russian text has its English one, and no identifier stands twice. A shader of the
interface gets every texture it reads from its script: one left out reads as nothing, and the materials go black. A window
floats: none of its panes, rails and strips lies at an edge of the screen.
"""
import re
import sys
import xml.etree.ElementTree as ET
from pathlib import Path

ROOT = Path(__file__).resolve().parents[2]
DATA = ROOT / "packaging/dead-air-x64/compatibility/gamedata"
UI = DATA / "configs/ui"
TEXT = DATA / "configs/text"
SHADERS = DATA / "shaders/r3"
SOURCES = ["src/xrUICore", "src/xrInterface", "src/xrGame"]
# Files that hold rows of data and not nodes of a window.
NOT_A_LAYOUT = {"ui_theme.xml", "ui_themes.xml", "ui_looks.xml"}

# Nodes one of the two formats has and the other has no room or no need for; the windows ask for them as optional ones.
ONE_FORMAT = {
    # the bench: the wide one keeps the load over the bag, the narrow one the money
    "actor_menu.xml": ("workshop:actor_weight_bar", "workshop:actor_money_static"),
    # the rank stands on the card, or in the sheet where the card is narrow
    "pda_relations.xml": ("companion_item:rank", "companion_sheet:rank"),
    # a word, or a sign where the row of buttons is narrow
    "ui_mods.xml": ("main:update_all:",),
}

# What a window is made of; the pages of the PDA are counted from the corner of its glass, not of the screen.
PANES = {"case", "case_box", "panel", "card", "net", "strip", "post", "rail", "bar", "talk_panel", "talk_card", "pda_rim"}
IN_THE_GLASS = re.compile(r"pda_(?!16)\w+\.xml")
# Pages whose places are counted from the corner of another node.
PAGES_OF_A_WINDOW = {"ui_debug_main": "tab_"}
SCREEN = 1024, 768

faults = []


def fault(path, words):
    faults.append(f"{path.relative_to(ROOT).as_posix()}: {words}")


def read(path):
    raw = path.read_bytes()
    declared = re.search(rb'encoding="([^"]+)"', raw[:120])
    return raw.decode(declared[1].decode() if declared else "utf-8")


def tree(path):
    text = re.sub(r"<\?xml.*?\?>", "", read(path), count=1).lstrip("\ufeff")
    try:
        return ET.fromstring(re.sub(r"^\s*#include.*$", "", text, flags=re.M))
    except ET.ParseError as error:
        fault(path, f"is not read: {error}")


def paths(node, at=""):
    for child in node:
        if isinstance(child.tag, str):
            here = f"{at}{child.tag}"
            yield here
            yield from paths(child, here + ":")


def theme():
    looks, colours, seeds = set(), set(), set()
    for path in sorted(UI.glob("ui_theme.xml")):
        root = tree(path)
        if root is None:
            continue
        looks |= {s.get("name") for s in root.iter("style")}
        colours |= {c.get("name") for c in root.iter("color")}
        seeds |= {s.get("name") for s in root.iter("seed")}
    return looks, colours, seeds


def looks_asked(node):
    for n in node.iter():
        if not isinstance(n.tag, str):
            continue
        for name in ("shape", "style", "base"):
            value = n.get(name)
            if value and re.fullmatch(r"[a-z][a-z0-9_]*", value) and (name != "style" or n.tag in ("shape", "glyph")):
                yield value
        for value in n.attrib.values():
            if value.startswith("$"):
                yield value.split("#")[0]


def check_edges(path, node, left=0.0, top=0.0, at=""):
    page = PAGES_OF_A_WINDOW.get(path.stem.removesuffix("_16"))
    for child in node:
        if not isinstance(child.tag, str) or (page and child.tag.startswith(page)):
            continue
        x, y, width, height = (float(child.get(key) or 0) for key in ("x", "y", "width", "height"))
        x, y = (left + x, top + y) if child.get("width") else (left, top)
        if child.get("shape") in PANES and width and height:
            if x < 2 or y < 2 or SCREEN[0] - 2 < x + width < SCREEN[0] * 1.1 or SCREEN[1] - 2 < y + height < SCREEN[1] * 1.1:
                fault(path, f"{at}{child.tag} ({child.get('shape')}) lies at an edge of the screen")
        check_edges(path, child, x, y, f"{at}{child.tag}:")


def check_layouts(looks, colours):
    for path in sorted(UI.glob("*.xml")):
        root = tree(path)
        if root is None:
            continue
        for asked in sorted(set(looks_asked(root))):
            if asked[0] == "$" and asked[1:] not in colours:
                fault(path, f"no colour {asked} in ui_theme.xml")
            elif asked[0] != "$" and asked not in looks:
                fault(path, f"no look {asked} in ui_theme.xml")
        wide = path.with_name(path.stem + "_16.xml")
        if path.name in NOT_A_LAYOUT or not wide.exists():
            continue
        other = tree(wide)
        if other is None:
            continue
        if not IN_THE_GLASS.fullmatch(path.name):
            check_edges(path, root)
            check_edges(wide, other)
        by_format = ONE_FORMAT.get(path.name, ())
        here, there = ({p for p in paths(t) if not p.startswith(by_format)} if by_format else set(paths(t)) for t in (root, other))
        for file, lost in ((path, sorted(there - here)), (wide, sorted(here - there))):
            if lost:
                more = f" and {len(lost) - 5} more" if len(lost) > 5 else ""
                fault(file, f"has not the nodes its pair has: {', '.join(lost[:5])}{more}")


def check_sources(looks, colours, seeds):
    for folder in SOURCES:
        for path in sorted((ROOT / folder).rglob("*.cpp")):
            text = path.read_text(encoding="utf-8", errors="replace")
            for name in re.findall(r'UITheme::Skin\("([^"]+)"\)', text):
                if name not in looks:
                    fault(path, f"no look {name} in ui_theme.xml")
            for name in re.findall(r'UITheme::Color\("([^"]+)"', text):
                if name not in colours and name not in seeds:
                    fault(path, f"no colour {name} in ui_theme.xml")


def check_texts():
    known = {}
    for language in ("rus", "eng"):
        ids = known[language] = {}
        for path in sorted((TEXT / language).glob("*.xml")):
            root = tree(path)
            if root is None:
                continue
            for string in root.iter("string"):
                name = string.get("id")
                if name in ids and path.name.startswith("dead_air_x64") and ids[name].startswith("dead_air_x64"):
                    fault(path, f"{name} is in {ids[name]} as well")
                ids[name] = path.name
    # The English files translate the texts of the base content too, so they hold more. A Russian file under another name
    # corrects texts of the game, whose English ones stay.
    for name, where in sorted(known["rus"].items()):
        if where.startswith("dead_air_x64") and name not in known["eng"]:
            fault(TEXT / "rus" / where, f"{name} has no English text")


def check_shaders():
    for script in sorted(SHADERS.glob("xms_ui_*.s")):
        text = re.sub(r"--.*", "", read(script))
        given = set(re.findall(r'(?:dx10texture|sampler)\s*\(\s*"(\w+)"', text))
        for pixel in re.findall(r':begin\s*\(\s*"[^"]+"\s*,\s*"([^"]+)"', text):
            source = read(SHADERS / f"{pixel}.ps")
            for header in re.findall(r'#include "(xms_ui_\w+\.h)"', source):
                source += read(SHADERS / header)
            asked = set(re.findall(r"\b(s_\w+)\s*\.\s*(?:Sample|Load|Gather)", re.sub(r"//.*", "", source)))
            for name in sorted(asked - given):
                fault(script, f"{pixel}.ps reads {name}, which nothing gives it")


looks, colours, seeds = theme()
check_layouts(looks, colours)
check_sources(looks, colours, seeds)
check_texts()
check_shaders()
print("\n".join(faults) or "the layouts, the theme and the texts agree")
sys.exit(bool(faults))
