# Copyright (c) 2026 Grizzly
# Released under the MIT licence, see License.txt
"""docs/dead-air/TEST_MATRIX.md, made of the checks, the suites, the instruments and the passes on record."""
import json
import re
from pathlib import Path

import registry

ROOT = registry.ROOT
FILE = ROOT / "docs/dead-air/TEST_MATRIX.md"
PASSED = ROOT / "tools/check/passed.json"
HEAD = """# Test matrix

Written by `python tools/check.py --matrix` from `tools/check/checks.ini`, the first comments of `src/tests/*_tests.cpp`, the
heads of the instruments and `tools/check/passed.json`: a change of this file is a change of those. How the checks are run, what a
golden is and what makes a run of the game a pass: [`TESTING.md`](TESTING.md).
"""
INSTRUMENTS = re.compile(r"^tools/qa/(?!release-mock)(?!.*(^|/)qa_).*\.(ps1|py)$")


def passed():
    return json.loads(PASSED.read_text("utf-8")) if PASSED.is_file() else {}


def cell(text):
    return re.sub(r"\s+", " ", str(text)).replace("|", "\\|").strip()


def sentence(path):
    """The first sentence of a script's head."""
    text = re.sub(r"\A#![^\n]*\n", "", (ROOT / path).read_text("utf-8-sig"))
    if path.endswith(".py"):
        found = re.search(r'^(?:#[^\n]*\n)*\s*[ru]?"""(.*?)"""', text, re.S)
    else:
        found = re.search(r"\.SYNOPSIS\s*\n(.*?)(?:\n\s*\n|\n\s*\.[A-Z]+|#>)", text, re.S) or re.match(r"(?:\s*<#(.*?)#>)", text, re.S)
    said = found[1] if found else re.sub(r"(?m)^#+ ?", "", re.match(r"((?:#[^\n]*\n)*)", text)[1])
    said = re.sub(r"(?m)^\s*(Copyright|Released under).*$", "", said).strip()
    first = re.split(r"\n\s*\n", said)[0] if said else ""
    return cell(re.split(r"(?<=[a-z)\"`])[.:](?=\s+[A-Z`]|\s*$)", re.sub(r"\s+", " ", first))[0]).rstrip(".")


def instruments(checks):
    """The scripts of tools/qa that are no check and no part of another."""
    named = {check.script for check in checks.values()}
    return [path for path in registry.files() if INSTRUMENTS.match(path) and path not in named]


def text():
    checks = registry.load()
    record = passed()
    out = [HEAD, "## Checks", "",
           "`python tools/check.py <name>` runs one of them. Level: `quick` runs by default, `full` takes minutes or a build of the",
           "game, `game` starts the real game on the hidden desktop."]
    for area in dict.fromkeys(check.area for check in checks.values()):
        out += ["", f"### {area}", "", "| Check | Holds | Command | Needs | Level | On record |", "| --- | --- | --- | --- | --- | --- |"]
        for name, check in checks.items():
            if check.area != area:
                continue
            needs = [registry.machine.NEEDS[thing].says for thing in check.things] + [place for place in dict.fromkeys(check.places) if place != "runs"]
            last = record.get(name)
            seen = f"{last['day']}, `{last['commit']}`" if last else "with every change" if check.level == "quick" else "-"
            out.append(f"| `{name}` | {cell(check.proves)} | `{cell(check.run)}` | {', '.join(needs) or '-'} | {check.level} | {seen} |")

    suites, _ = registry.suites()
    out += ["", "## Suites of GrizzlyTests", "",
            "`ctest --preset windows-x64-dev -R \"^<suite>$\"` runs one. `golden`: compared with `src/tests/golden`; `gamedata`: a part of",
            "it reads a game and is skipped without one; `bench`: measures, in a preset of its own.", "",
            "| Suite | Holds | Labels | Tests | Goldens |", "| --- | --- | --- | --- | --- |"]
    names = {suite.name for suite in suites}
    for suite in suites:
        of = suite.name.removesuffix("_bench")
        says = f"the times of `{of}`" if of != suite.name and of in names else " ".join(dict.fromkeys(suite.says))
        goldens = ", ".join(f"`{golden}`" for golden in suite.goldens) if len(suite.goldens) < 8 else f"{len(suite.goldens)} of `{suite.name}/`"
        out.append(f"| `{suite.name}` | {cell(says)} | {', '.join(suite.labels)} | {suite.tests} | {goldens or '-'} |")

    out += ["", "## Instruments", "", "They run, show and measure; what they say is read by a person.", "", "| Script | Does |", "| --- | --- |"]
    out += [f"| `{path}` | {sentence(path)} |" for path in instruments(checks)]
    return "\n".join(out) + "\n"


def write():
    FILE.write_text(text(), "utf-8", newline="\n")
    return FILE.relative_to(ROOT).as_posix()
