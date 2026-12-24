# Copyright (c) 2026 Grizzly
# Released under the MIT licence, see License.txt
"""The one command that proves a change: every check of the repository, all at once or by name.

    python tools/check.py                     the quick checks whose files changed since they passed here
    python tools/check.py layers quests       these, whether or not anything changed
    python tools/check.py --level full        those too that take minutes or a build of the game
    python tools/check.py --level game        those too that start the real game, on the hidden desktop
    python tools/check.py --build             builds first the programs the chosen checks run
    python tools/check.py --has pwsh,go       the checks that need no more than this, and none of them may be passed over:
                                              for a machine whose equipment is known (.github/workflows/check.yml)
    python tools/check.py --list              what there is and what stands in its way here
    python tools/check.py --matrix            writes docs/dead-air/TEST_MATRIX.md
    python tools/check.py update_in_game --record      puts the passes on record, in tools/check/passed.json and the matrix

The checks are the sections of tools/check/checks.ini; docs/dead-air/TESTING.md tells of them. What each one said is in
build/check/<name>.log. Exit code: 0 when all that ran passed, 1 when one failed, 2 when it could not begin. A check this
machine cannot run is named with the reason and is no failure, but with --has.
"""
import argparse
import json
import os
import re
import subprocess
import sys
import threading
import time
from concurrent.futures import ThreadPoolExecutor
from datetime import date
from pathlib import Path

ROOT = Path(__file__).resolve().parents[1]
sys.path.insert(0, str(ROOT / "tools/check"))
import limited  # noqa: E402
import matrix  # noqa: E402
import needs  # noqa: E402
import places  # noqa: E402
import registry  # noqa: E402

LEFT = ROOT / "build/check"
SKIPPED = 77
BUILD_LIMIT = 4 * 3600
telling = threading.Lock()


def tell(verdict, name, seconds=None, said=""):
    with telling:
        print(f"{verdict:9}{name:22}{'' if seconds is None else f'{seconds:6.1f} s':>9}  {said}", flush=True)


def give_up(why):
    print(why, file=sys.stderr)
    raise SystemExit(2)


def tail(log, lines):
    text = re.sub(r"\x1b\[[0-9;]*[A-Za-z]", "", log.read_bytes().decode("utf-8", "replace"))
    return [line.rstrip() for line in text.splitlines() if line.strip()][-lines:]


def last_word(log):
    """The line that sums a check up: ctest's is not its last."""
    lines = tail(log, 400)
    return next((line for line in reversed(lines) if "tests passed" in line), lines[-1] if lines else "")[:150]


def surroundings():
    game = places.known("game")
    return {**os.environ, "GRIZZLY_UNATTENDED": "1", "PYTHONUTF8": "1", "GRIZZLY_TESTS_GAME": str(game or "")}


class Stand:
    """The lock of the stand, held through its own script: its word is on the screen of whoever waits for it."""

    def __enter__(self):
        self.holder = subprocess.Popen(needs.pwsh("tools/qa/stand/Hold-Lock.ps1", "stand"), cwd=ROOT, stdin=subprocess.PIPE,
                                       stdout=subprocess.PIPE, text=True, encoding="utf-8")
        for line in self.holder.stdout:
            if line.strip() == "held":
                return self
            tell("waiting", "stand", said=line.strip())
        give_up("the stand's lock was not given")

    def __exit__(self, *_):
        self.holder.communicate()


class Run:
    def __init__(self, options):
        self.options, self.tree = options, registry.tree()
        self.commit = registry.git("rev-parse", "--short=10", "HEAD").strip()
        self.passed, self.failed, self.kept, self.not_run = [], [], [], []

    def past(self, check):
        """The pass of these very files, or None."""
        file = LEFT / f"{check.name}.json"
        if not check.reads or not file.is_file():
            return None
        past = json.loads(file.read_text("utf-8"))
        return past if past["print"] == check.print(self.options.config, self.tree) else None

    def one(self, check):
        if why := check.lacking(self.options.config):
            return self.passed_over(check, why)
        if not self.options.names and not self.options.again and (past := self.past(check)):
            self.kept.append(check)
            return tell("same", check.name, said=f"passed on these files at {past['commit']}")
        if check.alone or check.lock:
            tell("...", check.name, said=f"{check.limit // 60} minutes at most")
        if check.lock:
            with Stand():
                return self.start(check)
        return self.start(check)

    def passed_over(self, check, why):
        self.not_run.append(check)
        tell("FAILED" if self.options.has is not None else "not run", check.name, said=why)

    def start(self, check):
        print_of = check.print(self.options.config, self.tree)
        file, log = LEFT / f"{check.name}.json", LEFT / f"{check.name}.log"
        file.unlink(missing_ok=True)
        began = time.monotonic()
        with open(log, "wb") as out:
            try:
                code = limited.run(check.command(self.options.config), check.limit, cwd=ROOT, env=surroundings(), stdout=out,
                                   stderr=subprocess.STDOUT)
            except FileNotFoundError as why:
                code = str(why)
        seconds = time.monotonic() - began
        said = last_word(log)
        if code == SKIPPED:
            return self.passed_over(check, said)
        if code == 0:
            self.passed.append(check)
            file.write_text(json.dumps({"commit": self.commit, "print": print_of, "seconds": round(seconds, 1), "said": said}, indent=1), "utf-8")
            return tell("ok", check.name, seconds, said)
        self.failed.append(check)
        why = f"still running after {check.limit} s" if code is None else code if isinstance(code, str) else f"exit code {code}"
        tell("FAILED", check.name, seconds, "\n".join([f"{why}; {log.relative_to(ROOT).as_posix()}"] + [f"    {line}" for line in tail(log, 25)]))

    def build(self, checks):
        """Makes the programs the checks lack."""
        lacks = {name for check in checks for name in check.things
                 if needs.NEEDS[name].made_here() and needs.NEEDS[name].lacking(self.options.config)}
        log = LEFT / "build.log"
        for made, commands in needs.orders([name for name in needs.NEEDS if name in lacks], self.options.config):
            names = ", ".join(need.says for need in made)
            began = time.time()
            tell("...", "build", said=names)
            with open(log, "wb") as out:
                failed = next((command for command in commands
                               if limited.run(command, BUILD_LIMIT, cwd=ROOT, stdout=out, stderr=subprocess.STDOUT) != 0), None)
            if failed:
                tell("FAILED", "build", time.time() - began, "\n".join([names] + [f"    {line}" for line in tail(log, 40)]))
                raise SystemExit(1)
            for need in made:
                mark = needs.stamp(need, self.options.config)
                mark.parent.mkdir(parents=True, exist_ok=True)
                mark.write_text("")
                os.utime(mark, (began, began))
            tell("ok", "build", time.time() - began, names)
        needs.newest.cache_clear()

    def all(self, checks):
        if self.options.build:
            self.build(checks)
        # What takes the machine for itself comes last, one after another.
        beside = [check for check in checks if not (check.alone or check.lock)]
        with ThreadPoolExecutor(self.options.jobs) as pool:
            list(pool.map(self.one, beside))
        for check in checks:
            if check.alone or check.lock:
                self.one(check)

    def record(self):
        if registry.git("status", "--porcelain").strip():
            give_up("a pass is recorded of a commit: the working tree is not one")
        rows = matrix.passed()
        for check in self.passed:
            rows[check.name] = {"commit": self.commit, "day": date.today().isoformat()}
        matrix.PASSED.write_text(json.dumps(rows, indent=1, sort_keys=True) + "\n", "utf-8", newline="\n")
        print(f"on record: {', '.join(check.name for check in self.passed) or 'nothing'}; {matrix.write()}")


def choose(options):
    checks = registry.load()
    if strange := [name for name in options.names if name not in checks]:
        give_up(f"no check is called {', '.join(strange)}: python tools/check.py --list")
    if options.names:
        return [checks[name] for name in options.names]
    levels = registry.LEVELS[:registry.LEVELS.index(options.level) + 1]
    chosen = [check for check in checks.values() if check.level in levels]
    if options.has is not None:
        has = set(filter(None, re.split(r"[ ,]+", options.has)))
        if strange := has - needs.NEEDS.keys() - places.names().keys():
            give_up(f"nothing a check needs is called {', '.join(sorted(strange))}: tools/check/needs.py")
        chosen = [check for check in chosen if {*check.things, *check.places} <= has]
    return chosen


def main():
    parser = argparse.ArgumentParser(description=__doc__, formatter_class=argparse.RawDescriptionHelpFormatter)
    parser.add_argument("names", nargs="*")
    parser.add_argument("--level", choices=registry.LEVELS, default="quick")
    parser.add_argument("--has", metavar="need,need", help="'' for nothing at all")
    parser.add_argument("--build", action="store_true")
    parser.add_argument("--again", action="store_true", help="what passed on these files too")
    parser.add_argument("--config", choices=("Debug", "Dev", "Release"), default="Dev")
    parser.add_argument("--jobs", type=int, default=max(2, (os.cpu_count() or 4) // 2))
    parser.add_argument("--list", action="store_true")
    parser.add_argument("--matrix", action="store_true")
    parser.add_argument("--record", action="store_true")
    options = parser.parse_args()

    if options.matrix:
        print(matrix.write())
        return 0
    if options.list:
        options.level = "game"
        for check in choose(options):
            print(f"{check.level:6}{check.name:22}{check.lacking(options.config) or 'can run'}")
        return 0

    LEFT.mkdir(parents=True, exist_ok=True)
    began = time.monotonic()
    run = Run(options)
    run.all(choose(options))
    wrong = len(run.failed) + (len(run.not_run) if options.has is not None else 0)
    print(f"{len(run.passed)} passed, {len(run.kept)} the same as before, {len(run.not_run)} not run, {len(run.failed)} failed; "
          f"{time.monotonic() - began:.0f} s")
    if options.record:
        run.record()
    return 1 if wrong else 0


if __name__ == "__main__":
    sys.stdout.reconfigure(encoding="utf-8", errors="replace")
    sys.exit(main())
