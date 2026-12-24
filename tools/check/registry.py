# Copyright (c) 2026 Grizzly
# Released under the MIT licence, see License.txt
"""The list of the repository's checks (tools/check/checks.ini) and of the suites of GrizzlyTests, as tools/check.py and
docs/dead-air/TEST_MATRIX.md read them.

    python tools/check/registry.py      what is wrong with the list itself; exit code 1 when something is
"""
import configparser
import fnmatch
import hashlib
import re
import subprocess
import sys
from dataclasses import dataclass, field
from functools import cached_property
from pathlib import Path

ROOT = Path(__file__).resolve().parents[2]
sys.path[:0] = [str(ROOT / "tools"), str(ROOT / "tools/check")]
import needs as machine  # noqa: E402
import places  # noqa: E402

LIST = ROOT / "tools/check/checks.ini"
LEVELS = "quick", "full", "game"
KEYS = "area", "proves", "run", "needs", "level", "limit", "reads", "alone", "lock"
PLACE = re.compile(r"\{(\w+)\}")
OWN = "bin", "config", "preset"
# What is a check by its name and has to be in the list.
CHECKS = re.compile(r"(?i)(^|/)(Test|Check)-[^/]*\.(ps1|py)$|(^|/)(test_|check_)[^/]*\.py$|(^|/)test_[^/]*\.lua$")


@dataclass
class Check:
    name: str
    area: str
    proves: str
    run: str
    needs: list
    level: str
    limit: int
    reads: list
    alone: bool
    lock: str

    @cached_property
    def places(self):
        """The places of the machine the command or its needs name."""
        return [name for name in PLACE.findall(f"{self.run} {' '.join(self.needs)}") if name not in OWN]

    @cached_property
    def things(self):
        """The needs that are no places, with what runs the command among them."""
        runner = {"pwsh": ["pwsh"], "lua": ["luajit"]}.get(self.run.split()[0], [])
        return list(dict.fromkeys(runner + [name for name in self.needs if not PLACE.fullmatch(name)]))

    @cached_property
    def script(self):
        words = self.run.split()
        return words[1] if words[0] in ("python", "lua", "pwsh") else ""

    def command(self, config):
        words = {"bin": str(ROOT / machine.folder(config)), "config": config,
                 "preset": f"{'windows' if machine.WINDOWS else 'linux'}-x64-{config.lower()}"}
        first, *rest = [PLACE.sub(lambda m: words[m[1]] if m[1] in words else str(places.find(m[1])), word) for word in self.run.split()]
        if first == "python":
            return [sys.executable, *rest]
        if first == "lua":
            return [sys.executable, "tools/nq/run_lua.py", *rest]
        if first == "pwsh":
            return machine.pwsh(*rest)
        return [first, *rest]

    def lacking(self, config):
        """Why it cannot run on this machine, or None."""
        for name in self.places:
            try:
                path = places.find(name)
            except places.Unknown as why:
                return str(why)
            if name != "runs" and not path.exists():
                return f"{name} is not there: {path}"
        return next((why for name in self.things if (why := machine.NEEDS[name].lacking(config))), None)

    def depends(self, path):
        return path == self.script or any(within(path, rule) for rule in self.reads)

    def print(self, config, tree):
        """What a pass is a pass of: the row, the files it reads and the programs it runs."""
        told = hashlib.sha1(f"{self.run} {config}".encode())
        for path, blob in tree.items():
            if self.depends(path):
                told.update(f"{path} {blob}\n".encode())
        for name in self.things:
            if path := machine.NEEDS[name].path(config):
                at = path.stat()
                told.update(f"{name} {at.st_size} {at.st_mtime_ns}\n".encode())
        return told.hexdigest()


def within(path, rule):
    if any(sign in rule for sign in "*?["):
        return fnmatch.fnmatchcase(path, rule)
    return path == rule or path.startswith(rule + "/")


def load():
    """The checks by name, in the order of the list."""
    parser = configparser.ConfigParser(interpolation=None, comment_prefixes=(";",))
    parser.read(LIST, encoding="utf-8")
    found = {}
    for name in parser.sections():
        row = parser[name]
        if strange := [key for key in row if key not in KEYS]:
            raise SystemExit(f"{LIST}: [{name}] has {', '.join(strange)}, which nothing reads")
        if missing := [key for key in ("area", "proves", "run") if not row.get(key)]:
            raise SystemExit(f"{LIST}: [{name}] does not say {', '.join(missing)}")
        found[name] = Check(name, row["area"], row["proves"], row["run"], row.get("needs", "").split(), row.get("level", "quick"),
                            row.getint("limit", 120), row.get("reads", "").split(), row.getboolean("alone", False), row.get("lock", ""))
    return found


def git(*arguments, said=""):
    return subprocess.run(["git", *arguments], cwd=ROOT, input=said.encode("utf-8"), capture_output=True, check=True).stdout.decode("utf-8")


def tree():
    """Every file git knows or would take, with what it holds now: {path: blob}."""
    files = {}
    for row in git("ls-files", "-s", "-z").split("\0")[:-1]:
        about, path = row.split("\t", 1)
        files[path] = about.split()[1]
    changed = git("diff", "--name-only", "-z").split("\0")[:-1] + git("ls-files", "-o", "--exclude-standard", "-z").split("\0")[:-1]
    here = [path for path in changed if (ROOT / path).is_file()]
    # The names a commit of them will give: what passed before it has passed after it.
    files.update(zip(here, git("hash-object", "--stdin-paths", said="\n".join(here)).split()))
    for path in changed:
        if not (ROOT / path).exists():
            files.pop(path, None)
    return files


@dataclass
class Suite:
    name: str
    files: list = field(default_factory=list)
    labels: list = field(default_factory=list)
    tests: int = 0
    goldens: list = field(default_factory=list)
    says: list = field(default_factory=list)  # a word for each file


def heads(text):
    """The first comment of a C++ file after its licence, among its includes or right after them, as one line, or ""."""
    lines = []
    for line in text.splitlines():
        if not line.startswith("//"):
            if lines or line.strip() and not line.startswith("#"):
                break
            continue
        words = line.lstrip("/").strip()
        if words.startswith(("Copyright", "Released under")):
            continue
        if not words and lines:
            break
        lines.append(words)
    return " ".join(lines).strip()


def suites():
    """The suites of GrizzlyTests as src/tests/suites.cmake finds them, by name. One may stand in several files."""
    folder = ROOT / "src/tests"
    goldens = [path.relative_to(folder / "golden").as_posix() for path in sorted((folder / "golden").rglob("*.txt"))]
    found = {}
    for path in sorted(folder.glob("*_tests.cpp")):
        text = path.read_text("utf-8")
        named = re.findall(r'"([\w/.]+)"', text)
        labels = ["golden"] if re.search(r"golden(_list|_folder)?\(", text) else ["unit"]
        if re.search(r"tests::(mount_game|game_folder)\(", text):
            labels.append("gamedata")
        names = re.findall(r"(?m)^TEST\(([a-z0-9_]+),", text)
        for name in dict.fromkeys(names):
            suite = found.setdefault(name, Suite(name))
            suite.files.append(path.name)
            suite.tests += names.count(name)
            suite.says.append(heads(text))
            if name.endswith("_bench"):
                suite.labels = ["bench"]
            else:
                suite.labels = list(dict.fromkeys(suite.labels + labels))
                # By its name, or as a folder of the suite's.
                suite.goldens += [golden for golden in goldens if golden not in suite.goldens and (
                    golden in named or golden.startswith((f"{name}/", *(word for word in named if word.endswith("/")))))]
    return sorted(found.values(), key=lambda suite: suite.name), goldens


def files():
    """Every file of the sources, those a commit has yet to take among them."""
    named = git("ls-files", "-z", "--cached", "--others", "--exclude-standard").split("\0")[:-1]
    return sorted(path for path in set(named) if (ROOT / path).is_file())


def wrong():
    """What the list does not hold to."""
    checks, names = load(), files()
    for name, check in checks.items():
        for need in check.things:
            if need not in machine.NEEDS:
                yield f"checks.ini [{name}]: no need is called {need} (tools/check/needs.py)"
        for place in check.places:
            if place not in places.names():
                yield f"checks.ini [{name}]: no place is called {place} (tools/places.json)"
        if check.level not in LEVELS:
            yield f"checks.ini [{name}]: a level is one of {', '.join(LEVELS)}"
        if check.script and not (ROOT / check.script).is_file():
            yield f"checks.ini [{name}]: there is no {check.script}"
        for rule in check.reads:
            if not any(within(path, rule) for path in names):
                yield f"checks.ini [{name}]: nothing is {rule}"
    listed = {check.script.replace("\\", "/") for check in checks.values()}
    for path in names:
        if path.startswith("tools/") and CHECKS.search(path) and path not in listed:
            yield f"{path}: a check by its name, and tools/check/checks.ini does not know it"

    found, goldens = suites()
    for suite in found:
        for file, says in zip(suite.files, suite.says):
            if not says:
                yield f"src/tests/{file}: its first comment says what it holds; there is none"
    named = {golden for suite in found for golden in suite.goldens}
    for golden in goldens:
        if golden not in named:
            yield f"src/tests/golden/{golden}: no suite names it"

    import matrix
    for path in matrix.instruments(checks):
        if not matrix.sentence(path):
            yield f"{path}: its head says what it does; there is none"
    if matrix.text() != matrix.FILE.read_text("utf-8"):
        yield f"{matrix.FILE.relative_to(ROOT).as_posix()} is not what the lists make: python tools/check.py --matrix"


def main():
    found = list(dict.fromkeys(wrong()))
    print("\n".join(found + [f"{len(load())} checks, {len(suites()[0])} suites: {len(found)} wrong"]))
    return 1 if found else 0


if __name__ == "__main__":
    sys.stdout.reconfigure(encoding="utf-8", errors="replace")
    sys.exit(main())
