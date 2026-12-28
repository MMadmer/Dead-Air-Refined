# Copyright (c) 2026 Grizzly
# Released under the MIT licence, see License.txt
"""The code of the life of the world names no content, and its data only what the base content has
(docs/dead-air/LIFE.md, 3).

  python tools/check/life_names.py                      the names that stand where they must not; exit code 1 when any is told
  python tools/check/life_names.py --record <configs>   writes life_names.txt anew from an unpacked `gamedata/configs` that
                                                        holds the files of every released edition of the base content

life_names.txt has the names of the communities, levels, smart terrains, squads, species, creatures and items, their classes, the
properties of items and the marks of the map. The configs themselves are the game's and not in the repository.

In the data, dead_air_x64_life*.ltx, every word is a number, a word the code that reads it knows, a row or a section of the data
itself, a text, or a name of the content; [life_faction_<name>] and [life_pair_<a>_<b>] name communities, and a key of KEYS names
what it is about. So a slip of the pen and a name of somebody else's content are found alike.

In the code and the scripts no string is a name of the content or has the word of a community or a species in it, and no word of a
script is one. No string but in WAYS is a piece of the name of a job or a way: the one rule of how the base content calls them
stands there. The words of the mechanism, src/xrLife/Names.h, and those of ORDINARY are the engine's before they are the content's.
"""
import argparse
import collections
import pathlib
import re
import sys
import textwrap

import layers

REPO = pathlib.Path(__file__).resolve().parents[2]
LIST = "tools/check/life_names.txt"
GAMEDATA = "packaging/dead-air-x64/compatibility/gamedata/"
KINDS = ("community", "level", "terrain", "squad", "species", "creature", "item", "class", "property", "mark")

DATA = GAMEDATA + "configs/dead_air_x64_life*.ltx"
MAIN = GAMEDATA + "configs/dead_air_x64_life.ltx"
DECISIONS = GAMEDATA + "configs/dead_air_x64_life_decisions.ltx"  # names of functions and digests of their texts
CODE = ["src/xrLife/*", "src/xrGame/alife/far_reader.*"] + [f"src/xrGame/{folder}/life_*" for folder in ("alife", "run", "script")]
SCRIPTS = [GAMEDATA + "scripts/dead_air_x64_life*.script"]
TEXTS = GAMEDATA + "configs/text/*/*.xml"
MECHANISM = "src/xrLife/Names.h"
CLASSES = ["src/xrGame/base/clsid_game.h", "src/xrGame/base/object_factory_spawner.h"]
WAYS = "src/xrGame/alife/life_seats.cpp"

# What a key of a kind of rows names, where that is one kind of names and nothing else. Of the classes the engine has some that
# no section uses (CLASSES); "AB*" are all that begin so.
KEYS = {
    ("life", "neutral"): "terrain",
    ("life", "never_falls"): "terrain",
    ("life", "radio_things"): "item",
    ("life", "not_beasts"): "class",
    ("faction", "joins"): "community",
    ("faction", "turns_into"): "community",
    ("faction", "sources"): "terrain",
    ("squad", "squads"): "squad",
    ("squad", "factions"): "community",
    ("calling", "people"): "creature",
    ("calling", "marks"): "mark",
    ("family", "species"): "species",
    ("family", "sections"): "creature",
    ("family", "classes"): "class",
    ("region", "levels"): "level",
    ("region", "terrains"): "terrain",
    ("goods", "classes"): "class",
    ("goods", "any"): "property",
    ("goods", "none"): "property",
}
VALUES = {"true", "false", "on", "off", "yes", "no", "none"}

# The player, the two classes of creatures the scripts tell apart, and the logic of a trader.
ORDINARY = {"actor", "monster", "stalker", "trader"}
# The words the base content makes the names of jobs and of their ways from: <terrain>_<word>_<number>.
JOBS = {"walker", "camper", "sniper", "sleep", "sleeper", "guard", "collector", "patrol", "surge", "animpoint", "campfire", "point", "home"}

WORD = re.compile(r"(?<![\w.-])[A-Za-z_][\w.-]*\*?")
LUA = re.compile(r"--\[(=*)\[.*?\]\1\]|--[^\n]*|\[(=*)\[(.*?)\]\2\]|\"((?:\\.|[^\"\\\n])*)\"|'((?:\\.|[^'\\\n])*)'", re.S)


def files(patterns):
    return sorted({path for pattern in patterns for path in REPO.glob(pattern) if path.is_file()})


def named(path):
    return path.relative_to(REPO).as_posix()


# ---- the list ----------------------------------------------------------------------------------------------------------

def sections(paths):
    """The sections of configs: name -> (keys, parents), all in small letters; one of several files is what they say together."""
    found = {}
    for path in sorted(paths):
        keys = None
        for line in path.read_text(encoding="cp1251", errors="replace").split("\n"):
            line = re.split(r";|//", line, maxsplit=1)[0].strip()
            if head := re.match(r"\[([^\]]+)\]\s*:?(.*)", line):
                keys, parents = found.setdefault(head[1].strip().lower(), ({}, []))
                parents += [name.strip().lower() for name in head[2].split(",") if name.strip()]
            elif keys is not None and line:
                key, _, value = line.partition("=")
                keys.setdefault(key.strip().lower(), value.strip().strip('"').lower())
    return found


def value_of(all_sections, name, key):
    """A key of a section, its own or of the last parent that has it."""
    keys, parents = all_sections.get(name, ({}, ()))
    return keys[key] if key in keys else next(filter(None, (value_of(all_sections, parent, key) for parent in reversed(parents))), None)


def numbers_of(all_sections, name):
    """The keys of a section that have a number, those of its parents among them."""
    keys, parents = all_sections.get(name, ({}, ()))
    own = {key for key, value in keys.items() if re.fullmatch(r"-?[\d.]+", value)}
    return own.union(*(numbers_of(all_sections, parent) for parent in parents))


def content(configs):
    """Every name of the base content by its kind."""
    everything = sections(path for path in configs.rglob("*.ltx")
                          if path.relative_to(configs).parts[0] != "scripts" and not path.name.startswith("dead_air_x64_life"))
    creatures = {name for name in sections(configs.glob("creatures/*.ltx")) if value_of(everything, name, "class")}
    squads = sections(configs.glob("misc/squad_descr*.ltx"))
    logic = {path.stem.lower() for path in configs.glob("scripts/**/smart/*.ltx")}
    graph = sections([configs / "game_graphs.ltx"])["location_0"][0].values()
    levels = sections([configs / "game_levels.ltx", configs / "game_maps_single.ltx"])
    spots = (re.findall(r"(?m)^\s*level_spot\s*=([^;\n]*)", path.read_text(encoding="cp1251", errors="replace"))
             for path in configs.glob("scripts/**/*.ltx"))
    items = {name for name in everything if name not in creatures and not name.startswith("mp_")
             and value_of(everything, name, "class") and value_of(everything, name, "inv_name")}
    return {
        # The names and the numbers of their teams take turns.
        "community": {word.strip() for word in everything["game_relations"][0]["communities"].split(",")[::2]},
        "level": {keys["name"] for keys, _ in levels.values() if keys.get("name")},
        "terrain": set(sections([configs / "misc/simulation_objects_props.ltx"])) & (logic | set(graph)),
        "squad": {name for name in squads if value_of(squads, name, "faction")},
        "species": {value_of(everything, name, "species") for name in creatures} - {None},
        "creature": creatures,
        "item": items,
        "class": {value for name in everything if re.fullmatch(r"\w{1,8}", value := value_of(everything, name, "class") or "")},
        "property": {key for name in items for key in numbers_of(everything, name) if WORD.fullmatch(key)},
        "mark": {word for found in spots for line in found for word in WORD.findall(re.sub(r"\{[^}]*\}|%[^%]*%", " ", line.lower()))}
                - {"nil"},
    }


def record(configs):
    out = ["# The names of the base content. Written by tools/check/life_names.py --record.\n"]
    for kind, names in content(configs).items():
        if not names:
            print(f"{configs}: no {kind} there")
            return 1
        out.append(f"\n[{kind}]\n" + textwrap.fill(" ".join(sorted(names)), 120, break_long_words=False, break_on_hyphens=False) + "\n")
    (REPO / LIST).write_text("".join(out), encoding="utf-8", newline="\n")
    return 0


def recorded():
    """What the list has: name -> its kinds."""
    names, kind = collections.defaultdict(set), None
    for line in (REPO / LIST).read_text(encoding="utf-8").split("\n"):
        if line.startswith("["):
            kind = line.strip("[]")
        elif line and line[0] != "#":
            for name in line.split():
                names[name].add(kind)
    return names


# ---- what the files say ------------------------------------------------------------------------------------------------

def strings_of(path):
    """The strings of a source or a script: (line, text)."""
    text = path.read_text(encoding="utf-8", errors="replace").replace("\r\n", "\n")
    if path.suffix == ".script":
        for m in LUA.finditer(text):
            if (said := next((part for part in m.group(3, 4, 5) if part is not None), None)) is not None:
                yield text.count("\n", 0, m.start()) + 1, said
        return
    code = layers.COMMENT.sub(lambda m: "\n" * m.group(0).count("\n") or " " if m.group(0)[0] == "/" else m.group(0), text)
    code = re.sub(r"(?m)^[ \t]*#.*$", "", code)
    for m in re.finditer(r'"((?:\\.|[^"\\\n])*)"', code):
        yield code.count("\n", 0, m.start()) + 1, m.group(1)


def words_of_script(path):
    """The names a script calls things by: (line, word), without its strings and comments."""
    text = path.read_text(encoding="utf-8", errors="replace").replace("\r\n", "\n")
    text = LUA.sub(lambda m: "\n" * m.group(0).count("\n") or " ", text)
    for m in re.finditer(r"[A-Za-z_]\w*", text):
        yield text.count("\n", 0, m.start()) + 1, m.group(0)


def rows_of(path):
    """The lines of a config: (line, section, key or None for its head, value)."""
    section = ""
    for number, line in enumerate(path.read_text(encoding="cp1251").split("\n"), 1):
        line = re.split(r";|//", line, maxsplit=1)[0].strip()
        if head := re.match(r"\[([^\]]+)\]\s*:?(.*)", line):
            section = head[1].strip().lower()
            yield number, section, None, head[2].lower()
        elif line:
            key, _, value = line.partition("=")
            yield number, section, key.strip().lower(), value.strip().lower()


def mechanism():
    return {word for _, said in strings_of(REPO / MECHANISM) for word in WORD.findall(said)}


# ---- the check ---------------------------------------------------------------------------------------------------------

def of_the_code(names, own):
    """Names of content in the code and the scripts."""
    groups = {name for name, kinds in names.items() if kinds & {"community", "species"}} - ORDINARY - own
    places = {name for name, kinds in names.items() if kinds & {"level", "terrain", "squad"}}
    # (A creature or a thing that is called by one plain word is called as anything else may be.)
    things = {name for name, kinds in names.items() if kinds & {"creature", "item"} and re.search(r"[_\d]", name)}
    content_names = groups | places | things
    for path in files(CODE + SCRIPTS):
        if path.name == "CMakeLists.txt":
            continue
        for line, said in strings_of(path):
            for word in re.findall(r"\w+", said.lower()):
                if word in content_names:
                    kinds = ", ".join(sorted(names[word]))
                    yield f"{named(path)}:{line}: \"{word}\" is a name of the content ({kinds}): it belongs in the data"
                elif part := next((part for part in word.split("_") if part in groups), None):
                    yield f"{named(path)}:{line}: \"{word}\" has a name of the content in it, {part}: it belongs in the data"
                elif re.fullmatch(r"_\w+_", word) and JOBS & set(word.split("_")) and named(path) != WAYS:
                    yield f"{named(path)}:{line}: \"{word}\" is a piece of the names of jobs: what a job is {WAYS} says"
        if path.suffix == ".script":
            for line, word in words_of_script(path):
                if word.lower() in content_names:
                    yield f"{named(path)}:{line}: {word} is a name of the content: it belongs in the data"


def of_the_data(names):
    """Names in the data that the base content does not have."""
    paths = [path for path in files([DATA]) if named(path) != DECISIONS]
    if not (REPO / MAIN).is_file():
        yield f"{MAIN}: is not there"
    rows = [(path, *row) for path in paths for row in rows_of(path)]
    known = set(VALUES)
    for path in files(CODE + SCRIPTS):
        known |= {word for _, said in strings_of(path) for word in WORD.findall(said.lower())}
    for path in files([TEXTS]):
        known |= {word.lower() for word in re.findall(r'<string\s+id="([^"]+)"', path.read_text(encoding="cp1251", errors="replace"))}
    for _, _, section, key, _ in rows:
        known |= {section, key or section, re.sub(r"^life_[a-z]+_", "", section)}

    classes = {name for name, kinds in names.items() if "class" in kinds}
    for path in files(CLASSES):
        classes |= {word.lower() for word in re.findall(r'make_clsid\("(\w+) *"\)', path.read_text(encoding="utf-8", errors="replace"))}
    communities = {name for name, kinds in names.items() if "community" in kinds} | {"default"}
    pairs = {f"{one}_{other}" for one in communities for other in communities} | {"default"}
    for path, line, section, key, value in rows:
        at = f"{named(path)}:{line}: [{section}]"
        kind, _, row = section.removeprefix("life_").partition("_")
        if key is None and (kind == "faction" and row not in communities or kind == "pair" and row not in pairs):
            yield f"{at} names no community of the base content"
        wanted = KEYS.get((kind, key))
        for word in WORD.findall(value):
            if re.fullmatch(r"\w+\.\w+", word):  # a function of a script
                continue
            if wanted == "class":
                if not any(name == word or word[-1] == "*" and name.startswith(word[:-1]) for name in classes):
                    yield f"{at} {key}: {word} is no class of the base content or of the engine"
            elif wanted and wanted not in names.get(word, ()) and word not in VALUES:
                yield f"{at} {key}: {word} is no {wanted} of the base content"
            elif not wanted and word not in names and word not in known:
                yield f"{at} {key or 'its parents'}: {word} is neither a name of the base content nor a word of the life"


def main():
    parser = argparse.ArgumentParser(description=__doc__.split("\n", 1)[0])
    parser.add_argument("--record", type=pathlib.Path, metavar="CONFIGS")
    configs = parser.parse_args().record
    if configs:
        return record(configs)

    names = recorded()
    wrong = [f"{LIST}: has no {kind}" for kind in KINDS if not any(kind in kinds for kinds in names.values())]
    wrong += [*of_the_code(names, mechanism()), *of_the_data(names)]
    if wrong:
        print("\n".join(wrong))
        print(f"{len(wrong)} faults")
        return 1
    print(f"the life names nothing in its code, and in its data only what is among {len(names)} names of the base content")
    return 0


if __name__ == "__main__":
    sys.stdout.reconfigure(encoding="utf-8", errors="replace")
    sys.exit(main())
