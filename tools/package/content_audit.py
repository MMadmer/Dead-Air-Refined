# Copyright (c) 2026 Grizzly
# Released under the MIT licence, see License.txt
"""What of the content and of the overlay nothing can read (docs/dead-air/CONTENT_BUNDLES.md, "What nothing reads").

    python tools/package/content_audit.py                     every class with its size
    python tools/package/content_audit.py --list FILE         the paths that may be left out, one a line
    python tools/package/content_audit.py --details FILE      every class with its files
    python tools/package/content_audit.py --base ARCHIVE      an archive of another game this one is laid over: its files are read too

A file is read when it lies where the archives of the game have one, or when something that is read names it: a config, a
script, a layout, a shader, a model, a level, a spawn, a particle library, the code of the engine, an official module. What
only a file nobody reads names is not read either. Names the code puts together - a folder and a name, a name and a number -
cannot be followed: such a file is told apart and never listed. Nothing is written but the two files asked for.
"""
import argparse
import collections
import fnmatch
import hashlib
import itertools
import os
import re
import struct
import sys
import zlib
from concurrent.futures import ProcessPoolExecutor
from pathlib import Path

ROOT = Path(__file__).resolve().parents[2]
sys.path[:0] = [str(ROOT / "tools" / folder) for folder in ("", "qa/pieces", "qa/saves")]
from cut_piece import archive_index, chunk_map  # noqa: E402
from places import find  # noqa: E402
from scop_records import lzo1x_decompress  # noqa: E402

OVERLAY = ROOT / "packaging/dead-air-x64/compatibility/gamedata"
GAME_FILES = ROOT / "packaging/dead-air-x64/content/game-files.txt"
# What is read for the names in it. (The pictures, the sounds and the geometry of a level name nothing.)
NAMING = {"", ".ltx", ".ltxp", ".xml", ".xmlp", ".script", ".lua", ".seq", ".ini", ".txt", ".json", ".effect", ".storyasset", ".ps",
          ".vs", ".gs", ".hs", ".ds", ".cs", ".s", ".h", ".hlsl", ".hlsli", ".ogf", ".omf", ".thm", ".dm", ".xr", ".spawn", ".details",
          ".scene", ".grizzly", ".cpp", ".hpp", ".inl", ".md"}
# The roots whose files are asked for by their whole path below the root. The files of the others are asked for by name.
BY_PATH = {"textures", "meshes", "sounds", "anims"}
# What the engine puts at the end of a texture's name by itself (docs/dead-air/TEXTURE_MAPS.md).
DERIVED = ("#", "_bump", "_n", "_rma", "_t")
# Folders the game reads whole, whatever lies in them.
WHOLE = {
    "configs/text/": "a table of texts",
    "configs/environment/weathers/": "a weather",
    "configs/ui/textures_descr/": "a description of pictures",
    "scripts/": "a script, and the game starts every one",
}
FSL_SHADERS = 2
VEGETATION = ("flora", "details")

Said = collections.namedtuple("Said", "paths words patterns folders")


def said_in(text):
    """The names a text holds, the way files are asked for: lower case, `/`, no extension."""
    text = re.sub(r"[\\/]+", "/", text.lower())
    said = Said(set(), set(re.findall(r"[\w#\-]+", text)), set(), set())
    for token in re.findall(r"[\w#\-./*]*/[\w#\-./*]*", text):
        token = token.strip(".").lstrip("/")
        if "*" in token:
            # A folder and a star: `/*` of a comment and the noise of a binary file are no names.
            if re.fullmatch(r"(?:[\w\-]{2,}/)+[\w\-]*\*[\w.\-]*", token):
                said.patterns.add(token)
        elif token.endswith("/"):
            said.folders.add(token[:-1])
        else:
            bare = re.sub(r"\.\w+$", "", token)
            said.paths.update((token, bare))
            # (The script of a shader is called as its shader, with `_` for the folder.)
            said.words.add(bare.replace("/", "_"))
    return said


def names_of(name, data):
    """Of a file: what it says, and of a level the textures its surfaces wear, each with the folder of its shader."""
    if name.rsplit("/", 1)[-1] == "level":
        at, size = chunk_map(data)[FSL_SHADERS]
        worn = [line.split("/", 1) for line in data[at + 4:at + size].decode("cp1251").lower().split("\0") if "/" in line]
        return said_in("\n".join(name for _, names in worn for name in names.split(","))), \
            {(name.replace("\\", "/"), shader.split("\\")[0]) for shader, names in worn for name in names.split(",")[:1]}
    text = data.decode("cp1251", "replace")
    if "\0" not in text:
        return said_in(text), set()
    strings = re.findall(r"[^\x00-\x1f]{3,}", text)
    said = said_in("\n".join(strings))
    # (A name in a model may have a space.)
    said.paths.update(string.lower().replace("\\", "/") for string in strings if " " in string and "\\" in string)
    return said, set()


def narrowed(said, wanted):
    """Of what is said what is about the files that are asked after, a name with a star turned into the names it takes in."""
    with_star = [re.sub(r"\.\w+$", "", pattern) for pattern in said.patterns]
    met = itertools.chain.from_iterable(fnmatch.filter(wanted.paths, pattern) for pattern in with_star)
    return Said((said.paths & wanted.paths).union(met), said.words & wanted.words, set(), said.folders & wanted.folders)


def merged(parts):
    return Said(*(set().union(*column) for column in zip(*parts))) if parts else Said(set(), set(), set(), set())


def read_batch(archive, entries, wanted):
    """What some files of an archive say, or some files that lie as they are when there is no archive."""
    parts, worn = [], set()
    with open(archive, "rb") if archive else open(os.devnull, "rb") as file:
        for name, where in entries:
            if archive:
                at, size, packed, _ = where
                file.seek(at)
                data = file.read(packed)
                data = lzo1x_decompress(data, size) if packed != size else data
            else:
                data = Path(where).read_bytes()
            said, surfaces = names_of(name, data)
            parts.append(narrowed(said, wanted))
            worn |= surfaces
    return merged(parts), worn


def batches(files, size_of, most=8 << 20):
    batch, weight = [], 0
    for entry in files:
        batch.append(entry)
        weight += size_of(entry)
        if weight >= most:
            yield batch
            batch, weight = [], 0
    if batch:
        yield batch


def below(folder, *skipped):
    for path in sorted(folder.rglob("*")):
        if path.is_file() and not any(part in skipped for part in path.relative_to(folder).parts):
            yield path.relative_to(folder).as_posix().lower(), path


def digest(path):
    with open(path, "rb") as file:
        return hashlib.file_digest(file, "sha256").hexdigest() if hasattr(hashlib, "file_digest") else hashlib.sha256(file.read()).hexdigest()


def checksum(path):
    total = 0
    with open(path, "rb") as file:
        while part := file.read(1 << 20):
            total = zlib.crc32(part, total)
    return total


def picture(path):
    """The sides of a .dds, how many sizes of it it holds, and whether its pixels are compressed."""
    with open(path, "rb") as file:
        head = file.read(128)
    if head[:4] != b"DDS " or len(head) < 128:
        return None
    height, width = struct.unpack_from("<2I", head, 12)
    return width, height, max(1, struct.unpack_from("<I", head, 28)[0]), bool(struct.unpack_from("<I", head, 80)[0] & 4)


class Audit:
    """The files that ship - path below gamedata, where it lies - against what the game has and what is said."""

    def __init__(self, files, stock, levels):
        self.files, self.stock, self.levels = files, stock, levels
        self.reason = {}
        self.said = merged([])

    @staticmethod
    def asked(path):
        """The root of a file, and the name it is asked for by."""
        root, _, name = path.partition("/")
        return root, re.sub(r"\.\w+$", "", name)

    def wanted(self):
        paths, words, folders = set(), set(), set()
        for path in self.files:
            root, name = self.asked(path)
            stem = name.rsplit("/", 1)[-1]
            paths.update((name, f"{root}/{name}"))
            words.update((stem, stem.rstrip("0123456789"), stem.rstrip("0123456789_")))
            folders.update((name.rpartition("/")[0], path.rpartition("/")[0]))
        return Said(paths, words, set(), folders - {""})

    def __contains__(self, path):
        return path in self.reason or path in self.stock

    def season_of(self, path):
        """The picture a season's look stands for (docs/dead-air/SEASONS.md, "Texture folders")."""
        if not (cut := re.match(r"textures/seasons/\w+/(?:levels/(\w+)/)?(.+)$", path)):
            return None
        level, name = cut.groups()
        return f"levels/{level}/{name}" if level else f"textures/{name}"

    def why(self, path):
        """Why a file is read, as far as it is known by now."""
        if path in self.stock:
            return "in the place of one of the game's"
        for folder, meaning in WHOLE.items():
            if path.startswith(folder):
                return meaning
        root, name = self.asked(path)
        extension = path.rpartition(".")[2]
        if base := self.season_of(path):
            return "a season's look" if base in self or base in self.levels else None
        if name in self.said.paths or f"{root}/{name}" in self.said.paths:
            return "named"
        if extension == "xml" and name.endswith("_16") and f"{path[:-7]}.xml" in self:
            return "a layout for a wide screen"
        if extension == "thm" and f"{path[:-4]}.dds" in self:
            return "describes a picture that is read"
        if root == "textures":
            for end in DERIVED:
                if name.endswith(end) and any(f"textures/{name[:-len(end)]}.{kind}" in self for kind in ("dds", "ktx2")):
                    return "a map of a picture that is read"
        if root not in BY_PATH and name.rsplit("/", 1)[-1] in self.said.words:
            return "named"
        return None

    def doubt(self, path):
        """Why nobody can say that a file is not read."""
        _, name = self.asked(path)
        folder, _, stem = name.rpartition("/")
        if stem in self.said.words and folder in self.said.folders:
            return "its folder and its name are written apart"
        if stem in self.said.words:
            return "its name alone is written somewhere"
        if folder in self.said.folders or path.rpartition("/")[0] in self.said.folders:
            return "its folder is written somewhere"
        bare = stem.rstrip("0123456789")
        if bare != stem and {bare, bare.rstrip("_")} & self.said.words:
            return "its name without the number is written somewhere"
        return None

    def spread(self, own, judge):
        """What is read names more that is read."""
        moved = True
        while moved:
            moved = False
            for path in self.files:
                if path not in self.reason and (reason := judge(path)):
                    self.reason[path] = reason
                    moved = True
                    for held, new in zip(self.said, own.get(path, ())):
                        held |= new


def main():
    parser = argparse.ArgumentParser(description=__doc__, formatter_class=argparse.RawDescriptionHelpFormatter)
    parser.add_argument("--source", type=Path, help="the authoring tree of the content (tools/places.json, assets)")
    parser.add_argument("--game", type=Path, help="the installed game, for the archives of the original (tools/places.json, game)")
    parser.add_argument("--base", type=Path, action="append", default=[], help="an archive of another game this one may be laid over")
    parser.add_argument("--list", type=Path, help="write the paths that may be left out")
    parser.add_argument("--details", type=Path, help="write every class with its files")
    options = parser.parse_args()
    source = options.source or find("assets", "source", "gamedata")
    game = options.game or find("game")

    content, overlay = dict(below(source)), dict(below(OVERLAY))
    files = content | overlay
    sizes = {path: where.stat().st_size for path, where in files.items()}
    original = [game / line.split("\t")[2] for line in GAME_FILES.read_text("utf-8").splitlines() if line.count("\t") == 2 and ".xdb" in line]
    archives = original + options.base
    code = [("", path) for folder in ("src", "addons") for name, path in below(ROOT / folder, "tests", "backup", "temp") if path.suffix.lower() in NAMING]
    documents = [("", path) for _, path in below(ROOT / "docs") if path.suffix == ".md"]

    with ProcessPoolExecutor() as pool:
        held = {archive: {name.replace("\\", "/"): where for name, where in index.items()}
                for archive, index in zip(archives, pool.map(archive_index, archives))}
        stock = {name: where for index in held.values() for name, where in index.items()}
        audit = Audit(files, stock, {name for name in stock if name.startswith("levels/")})
        wanted = audit.wanted()

        def ask(archive, entries, size_of):
            return [pool.submit(read_batch, archive, batch, wanted) for batch in batches(entries, size_of)]

        asked = [job for archive, index in held.items()
                 for job in ask(archive, [(name, where) for name, where in index.items() if Path(name).suffix in NAMING and where[1]],
                                lambda entry: entry[1][1])]
        told = [job.result() for job in asked]
        ours = [job.result()[0] for job in ask(None, code, lambda entry: entry[1].stat().st_size)]
        written = merged([job.result()[0] for job in ask(None, documents, lambda entry: entry[1].stat().st_size)])
        naming = [path for path in files if Path(path).suffix in NAMING]
        own = dict(zip(naming, (said for said, _ in pool.map(read_batch, itertools.repeat(None), [[(path, files[path])] for path in naming],
                                                             itertools.repeat(wanted), chunksize=16))))
        same_size = collections.defaultdict(list)
        for path in content:
            same_size[sizes[path]].append(path)
        twins = [path for paths in same_size.values() if len(paths) > 1 for path in paths]
        hashes = dict(zip(twins, pool.map(digest, [content[path] for path in twins])))
        # (Only what every game has: one of another game is not there for the players of the first.)
        everywhere = {name: where for archive in original for name, where in held[archive].items()}
        alike = [path for path in content if path in everywhere and everywhere[path][1] == sizes[path]]
        equal = [path for path, value in zip(alike, pool.map(checksum, [content[path] for path in alike])) if value == everywhere[path][3]]

    audit.said = merged([said for said, _ in told] + ours)
    audit.spread(own, audit.why)
    doubtful = {path: why for path in files if path not in audit.reason and (why := audit.doubt(path))}
    audit.spread(own, lambda path: audit.why(path) or doubtful.get(path))
    unread = [path for path in files if path not in audit.reason]
    authors = Audit(files, {}, set())
    authors.said = written
    documented = {path for path in unread if authors.why(path) or authors.doubt(path)}
    unread = [path for path in unread if path not in documented]

    # Of the pictures in the place of the game's: whether the game itself shows them, and what on.
    worn = collections.defaultdict(set)
    for surface, shader in set().union(*(surfaces for _, surfaces in told)):
        worn[surface].add(shader)
    beside = merged([said for said, surfaces in told if not surfaces] + ours + [own[path] for path in own if path in audit.reason])
    shown, idle = [], []
    for path in content:
        root, name = Audit.asked(path)
        if root != "textures" or path not in stock:
            continue
        base = re.sub(r"(_bump)?#?$", "", name)
        # (A map of one picture may be named as the map of another.)
        if any(asked in beside.paths or f"textures/{asked}" in beside.paths for asked in (base, name, name.rstrip("#"))):
            continue
        if not worn[base]:
            idle.append(path)
        elif all(shader in VEGETATION for shader in worn[base]):
            shown.append(path)

    copies = collections.defaultdict(list)
    for path, value in hashes.items():
        copies[value].append(path)
    copies = [sorted(paths) for paths in copies.values() if len(paths) > 1]
    pictures = {path: seen for path in content if path.endswith(".dds") and (seen := picture(content[path]))}
    classes = [
        ("Nothing names them", unread, "no config, script, layout, model, level, shader or line of the engine reads them, and the game has no file there"),
        ("Equal to the game's own", equal, "the archives of the game hold the same bytes under the same name"),
        ("Named by a document alone", sorted(documented), "an interface for authors, or a document that is behind"),
        *((f"Not certain: {why}", [path for path in doubtful if doubtful[path] == why], "the code may put the name together")
          for why in sorted(set(doubtful.values()))),
        ("The same bytes under several names", [path for paths in copies for path in paths[1:]], "every name is asked for by itself"),
        ("Pictures of the game's that the game itself shows nowhere", idle, "no level, model, config or script of the game names them; a level or a model of a mod may"),
        ("Pictures only plants of the levels wear", shown, "logs, stumps, reeds, plants the data does not name and those of mods are still drawn by them"),
        ("Pictures without block compression", [path for path, seen in pictures.items() if not seen[3] and sizes[path] > 1 << 20], "larger than a megabyte"),
        ("Pictures of more than 4096 pixels", [path for path, seen in pictures.items() if max(seen[:2]) > 4096], "the engine loads them whole at texture_lod 0"),
    ]
    told_lines = [f"{len(content)} files of the content, {sum(sizes[path] for path in content) / 1e6:.1f} MB; {len(overlay)} of the overlay, "
                  f"{sum(sizes[path] for path in overlay) / 1e6:.1f} MB"]
    told_lines += [f"{sum(sizes[path] for path in paths) / 1e6:9.1f} MB {len(paths):5}  {name}" for name, paths, _ in classes]
    print("\n".join(told_lines))
    if options.list:
        options.list.write_text("".join(f"{path}\n" for path in sorted({*unread, *equal})), "utf-8", newline="\n")
    if options.details:
        text = ["# Content audit", "", told_lines[0], ""]
        for name, paths, meaning in classes:
            text += [f"## {name}", "", f"{len(paths)} files, {sum(sizes[path] for path in paths) / 1e6:.1f} MB: {meaning}.", ""]
            text += [f"- `{path}` {sizes[path]}" for path in sorted(paths)] + [""] * bool(paths)
        options.details.write_text("\n".join(text), "utf-8", newline="\n")


if __name__ == "__main__":
    sys.exit(main())
