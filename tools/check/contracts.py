# Copyright (c) 2026 Grizzly
# Released under the MIT licence, see License.txt
"""What programs that make modules rely on holds: tools/check/contracts.ini against the sources and the built programs.

    python tools/check/contracts.py            what does not hold; exit code 1 when something does not
    python tools/check/contracts.py --record   writes what a C interface has grown by into its record

A contract only grows. A word, a function or a recorded declaration that is gone or different is a fault, and so is one that is
new and in no list yet. Where the repository of the module editor is on this machine (the place "editor"), a copy it keeps of a
file of this one has to be that file as it is or as it was in an earlier commit: a copy that is behind is told and is no fault,
one this repository never had means the two went apart.
"""
import configparser
import functools
import json
import re
import struct
import subprocess
import sys
from pathlib import Path

ROOT = Path(__file__).resolve().parents[2]
sys.path[:0] = [str(ROOT / "tools"), str(ROOT / "tools/catalog")]
import places  # noqa: E402

LIST = ROOT / "tools/check/contracts.ini"
CASES = "src/tests/data/rules"
VERSION = "src/xrCore/ProductVersion.h"
KEYS = {"is", "words", "record", "version", "files", "says", "matches", "rule", "same"}


@functools.lru_cache(None)
def text(path):
    """A text file of the repository with '\\n' at the ends of its lines, or None."""
    path = ROOT / path
    return path.read_bytes().replace(b"\r\n", b"\n").decode("utf-8", "replace") if path.is_file() else None


def rows(value):
    """The rows of a key: the first word and what follows it."""
    for row in value.splitlines():
        if row.strip():
            first, _, rest = row.strip().partition(" ")
            yield first, rest.strip()


def number(version):
    return tuple(map(int, version.split(".")))


# ---- what a contract says ----

def words(value, fault):
    header = text(VERSION)
    game = re.search(r'DAR_VERSION_STRING "([\d.]+)"', header)[1]
    stated = re.search(r'define DAR_ENGINE_ABILITIES((?:\s*\\?\s*"[^"]*")+)', header)[1]
    stated = " ".join(re.findall(r'"([^"]*)"', stated)).split()
    listed = [(word, version) for version, more in rows(value) for word in more.split()]
    known = [word for word, _ in listed]
    for word, version in listed:
        if number(version) > number(game):
            fault(f"[{word}] came with {version}, and the game is {game}")
        if word not in stated:
            fault(f"the engine does not say {word} any more (DAR_ENGINE_ABILITIES)")
    for word in stated:
        if word not in known:
            fault(f"the engine says {word}, which has no version in this list")
        if f"// - {word}:" not in header:
            fault(f"{VERSION} does not say what {word} means")
    for word in {word for word in stated + known if stated.count(word) > 1 or known.count(word) > 1}:
        fault(f"{word} is there twice")
    for program in built("xrEngine.exe", VERSION):
        if (says := version_string(program.read_bytes(), "EngineAbilities")) != " ".join(stated):
            fault(f"{program.relative_to(ROOT).as_posix()} says it can do [{says}]")


def record(value, fault):
    header, path = next(rows(value))
    abi, now = interface(text(header))
    old_abi, then = recorded(text(path) or "abi 0\n")
    for name, declared in then.items():
        if name not in now:
            fault(f"{header} has no {name}, which programs call")
        elif now[name] != declared:
            fault(f"{header} declares {name} otherwise than callers were built with; another meaning is another name")
    added = [name for name in now if name not in then]
    if abi < old_abi or added and old_abi and abi == old_abi:
        fault(f"{header}: the number of the interface is {abi} and has to be above {old_abi}: it has {', '.join(added) or 'gone down'}")
    elif added or abi != old_abi:
        fault(f"{path} does not have {', '.join(added) or f'the number {abi}'}: python tools/check/contracts.py --record")
    for library in built(Path(header).stem + ".dll", header):
        there = exports(library.read_bytes())
        for name in now:
            if "VOX_API" in now[name] and name not in there:
                fault(f"{library.relative_to(ROOT).as_posix()} has no {name}")


def version(value, fault):
    newest, rest = next(rows(value))
    path, pattern = next(rows(rest))
    found = re.search(pattern, text(path) or "")
    if not found:
        fault(f"{path} says no version: {pattern}")
    elif int(found[1]) < int(newest):
        fault(f"{path} reads up to version {found[1]}, and version {newest} is written")


def files(value, fault):
    for path, _ in rows(value):
        if not (ROOT / path).is_file():
            fault(f"there is no {path}")


def says(value, fault):
    for path, words in rows(value):
        if words not in (text(path) or ""):
            fault(f"{path} has no {words}")


def matches(value, fault):
    for path, pattern in rows(value):
        if not re.search(pattern, text(path) or "", re.S):
            fault(f"{path} has nothing like {pattern}")


def rule(value, fault):
    name, held = next(rows(value))
    path = f"{CASES}/{name}"
    cases = text(path)
    if cases is None:
        return fault(f"there is no {path}")
    if name.endswith(".json"):
        cases = json.loads(cases)["cases"]
        if not cases:
            fault(f"{path} has no cases")
    if not held:
        fault(f"nothing of this repository is held to {path}")
    for by in held.split():
        if (ROOT / by) == Path(__file__).resolve():
            HELD[Path(name).stem](cases, fault)
        elif Path(name).stem not in (text(by) or ""):
            fault(f"{by} does not read {path}")


def same(value, fault):
    editor = places.known("editor")
    if not editor:
        return
    root = editor.parents[3]
    for path, copy in rows(value):
        if not (root / copy).is_file():
            fault(f"{root / copy} is not there, a copy of {path}")
            continue
        there = (root / copy).read_bytes().replace(b"\r\n", b"\n").decode("utf-8", "replace")
        if there == text(path):
            continue
        behind = next((at for at, was in enumerate(history(path)) if was == there), None)
        if behind is None:
            fault(f"{root / copy} is no {path} this repository ever had")
        else:
            print(f"{path}: the copy {root / copy} is behind by {behind} change(s) of it")


def catalog_paths(cases, fault):
    import catalog
    for case in cases:
        if (catalog.path_problem(case["path"]) is None) != case["allowed"]:
            fault(f"tools/catalog/catalog.py judges {case['path']!r} otherwise")


HELD = {"catalog_paths": catalog_paths}
CHECKS = {"words": words, "record": record, "version": version, "files": files, "says": says, "matches": matches, "rule": rule, "same": same}


# ---- what there is ----

def git(*arguments):
    return subprocess.run(["git", *arguments], cwd=ROOT, capture_output=True, check=True).stdout


def history(path):
    """A file as it is with its changes and as its last commits had it, the newest first."""
    for commit in git("log", "-60", "--format=%H", "--", path).decode().split():
        yield git("show", f"{commit}:{path}").replace(b"\r\n", b"\n").decode("utf-8", "replace")


def built(name, source):
    """The programs of this name that were built after the source was written."""
    return [path for path in (ROOT / "bin/x64").glob(f"*/{name}") if path.stat().st_mtime > (ROOT / source).stat().st_mtime]


def version_string(program, key):
    """A string of a program's version resource."""
    at = program.find((key + "\0").encode("utf-16-le"))
    if at < 0:
        return None
    # The value begins at the next multiple of four, its length in characters stands in the header before the key.
    start = at + 2 * (len(key) + 1)
    start += (start - (at - 6)) % 4
    end = start + 2 * struct.unpack_from("<H", program, at - 4)[0]
    return program[start:end].decode("utf-16-le").rstrip("\0")


def exports(library):
    """The names a DLL exports."""
    pe = struct.unpack_from("<I", library, 0x3C)[0]
    sections, optional = struct.unpack_from("<H", library, pe + 6)[0], struct.unpack_from("<H", library, pe + 20)[0]
    table = [struct.unpack_from("<IIII", library, pe + 24 + optional + 40 * i + 8) for i in range(sections)]

    def place(address):
        return next(raw + address - begin for size, begin, there, raw in table if begin <= address < begin + max(size, there))

    # The export table is the first directory of a 64-bit image.
    directory = place(struct.unpack_from("<I", library, pe + 24 + 112)[0])
    count, names = struct.unpack_from("<I", library, directory + 24)[0], place(struct.unpack_from("<I", library, directory + 32)[0])
    found = set()
    for i in range(count):
        at = place(struct.unpack_from("<I", library, names + 4 * i)[0])
        found.add(library[at:library.index(b"\0", at)].decode())
    return found


def interface(header):
    """The number of a C interface and its declarations by name, without comments, on one line each. An enumerator is a
    declaration of its own: an enumeration may get another one."""
    header = re.sub(r"//[^\n]*|/\*.*?\*/", "", header, flags=re.S)
    header = re.sub(r"(?ms)^#if .*?^#endif[^\n]*$", "", header)
    abi = int(re.search(r"#define \w+_ABI (\d+)", header)[1])
    found = {name: f"#define {name} {value.strip()}" for name, value in re.findall(r"(?m)^#define (\w+) (.+)$", header) if not name.endswith("_ABI")}
    code = re.sub(r"(?m)^#.*$", "", header)
    for declared in re.findall(r"[^;{}]+(?:\{[^{}]*\}[^;]*)?;", code):
        declared = " ".join(declared.split())
        if listed := re.fullmatch(r"enum (\w+) \{(.*)\};", declared):
            for one in filter(None, (part.strip() for part in listed[2].split(","))):
                found[one.split()[0]] = f"enum {listed[1]} {one}"
        else:
            found[re.search(r"(\w+)\)?\s*(?:\([^()]*\))?;$", declared)[1]] = declared
    return abi, found


def recorded(said):
    first, *lines = said.splitlines()
    return int(first.split()[1]), dict(line.split("\t", 1) for line in lines)


def write_records(contracts):
    for name in contracts.sections():
        if not (value := contracts[name].get("record")):
            continue
        header, path = next(rows(value))
        abi, now = interface(text(header))
        old_abi, then = recorded(text(path) or "abi 0\n")
        if any(now.get(one) != declared for one, declared in then.items()) or abi < old_abi or abi == old_abi and len(now) != len(then):
            sys.exit(f"{header}: a declaration is gone or changed, or its number was not raised")
        (ROOT / path).write_text(f"abi {abi}\n" + "".join(f"{one}\t{declared}\n" for one, declared in now.items()), "utf-8", newline="\n")
        print(f"{path}: {len(now)} declaration(s), number {abi}")


def main():
    if sys.argv[1:] not in ([], ["--record"]):
        sys.exit(__doc__)
    contracts = configparser.ConfigParser(interpolation=None, comment_prefixes=(";",))
    contracts.read(LIST, encoding="utf-8")
    if sys.argv[1:]:
        write_records(contracts)
        return 0
    faults = []
    for name in contracts.sections():
        contract = contracts[name]
        for key in contract:
            if key not in KEYS:
                faults.append(f"[{name}] has {key}, which nothing reads")
        if not contract.get("is") or len(contract) < 2:
            faults.append(f"[{name}] does not say what it is or what holds it")
        for key, check in CHECKS.items():
            if contract.get(key):
                check(contract[key], lambda what, name=name: faults.append(f"[{name}] {what}"))
    named = {next(rows(contracts[name]["rule"]))[0] for name in contracts.sections() if contracts[name].get("rule")}
    faults += [f"{CASES}/{path.name} is the rule of no contract" for path in sorted((ROOT / CASES).iterdir()) if path.name not in named]
    print("\n".join(faults) or f"{len(contracts.sections())} contracts hold")
    return bool(faults)


if __name__ == "__main__":
    sys.exit(main())
