# Copyright (c) 2026 Grizzly
# Released under the MIT licence, see License.txt
"""The search for inputs that break a reader of foreign files (src/tests/fuzz/fuzz.h).

    cmake --preset windows-x64-asan
    cmake --build --preset windows-x64-asan --target GrizzlyFuzz
    python tools/qa/fuzz.py [target ...] [--seconds 60] [--jobs 4] [--program GrizzlyFuzzGame] [--list]
    python tools/qa/fuzz.py motions --input <file>          one input: what the engine says of it and the report of what it breaks

Every target runs for its time over the corpus of its own in build/fuzz/<target>, which grows from run to run: the inputs
found so far, the target's seeds and what lies in src/tests/corpus/<target>. An input that breaks the reader is made as small
as it goes, reported with the first function of the engine in the stack and left in build/fuzz/<target>/broken. Once the
reader is fixed the input moves to src/tests/corpus/<target>: the suite "corpus" of GrizzlyTests holds it from then on.

Exit code: 0 nothing found, 1 a reader breaks, 2 the run could not start.
"""
import argparse
import os
import re
import shutil
import subprocess
import sys
from concurrent.futures import ThreadPoolExecutor
from pathlib import Path

ROOT = Path(__file__).resolve().parents[2]
WORK = ROOT / "build" / "fuzz"
CORPUS = ROOT / "src" / "tests" / "corpus"

# What one input may take before it is a finding. A file of a mod is read while the player waits.
SECONDS_OF_AN_INPUT = 10
MEGABYTES = 2048
BIGGEST_ALLOCATION = 1024


def environment(folder: Path) -> dict:
    temp = folder / "temp"
    shutil.rmtree(temp, ignore_errors=True)
    temp.mkdir(parents=True)
    options = "allocator_may_return_null=1:detect_odr_violation=0:symbolize=1:print_legend=0"
    return os.environ | {"TEMP": str(temp), "TMP": str(temp), "ASAN_OPTIONS": options, "GRIZZLY_UNATTENDED": "1"}


def start(program: Path, target: str, folder: Path, arguments: list, seconds: int) -> tuple[int, str]:
    log = folder / "log.txt"
    with open(log, "wb") as output:
        try:
            code = subprocess.run([program, f"--target={target}", *arguments], cwd=folder, env=environment(folder),
                                  stdout=output, stderr=subprocess.STDOUT, timeout=seconds).returncode
        except subprocess.TimeoutExpired:
            code = -1
    shutil.rmtree(folder / "temp", ignore_errors=True)
    return code, log.read_text("utf-8", "replace")


def options_of(folder: Path) -> list:
    return [f"-timeout={SECONDS_OF_AN_INPUT}", f"-rss_limit_mb={MEGABYTES}", f"-malloc_limit_mb={BIGGEST_ALLOCATION}",
            f"-artifact_prefix={folder / 'broken'}{os.sep}"]


def reason(log: str) -> str:
    """What went wrong and the first function of the engine's own code in the stack."""
    kind = re.search(r"ERROR: (?:AddressSanitizer|libFuzzer): ([^\r\n(]*)", log)
    said = kind.group(1).strip() if kind else "ended by itself"
    home = ROOT.as_posix().lower() + "/"
    for frame in re.finditer(r"#\d+ 0x[0-9a-f]+ in (.+?) ([A-Za-z]:\\[^\r\n]*)", log):
        name, place = frame.group(1), frame.group(2).replace("\\", "/")
        if place.lower().startswith(home) and not place[len(home):].startswith(("src/tests/", "src/xrCommon/")):
            return f"{said}: {name} ({place[len(home):]})"
    return said


def search(program: Path, target: str, seconds: int) -> list[str]:
    folder = WORK / target
    found, broken = folder / "found", folder / "broken"
    shutil.rmtree(broken, ignore_errors=True)
    for made in (found, broken):
        made.mkdir(parents=True, exist_ok=True)
    code, log = start(program, target, folder, [f"--seeds={folder / 'seeds'}"], 120)
    if code:
        return [f"{target}: the seeds are not made: {reason(log)}"]
    sources = [found, folder / "seeds"] + ([CORPUS / target] if (CORPUS / target).is_dir() else [])
    code, log = start(program, target, folder,
                      [*options_of(folder), f"-max_total_time={seconds}", "-use_value_profile=1", "-max_len=65536", "-close_fd_mask=1",
                       "-print_final_stats=1", *sources], seconds * 2 + 300)
    runs = re.search(r"stat::number_of_executed_units:\s*(\d+)", log)
    reached = re.findall(r"ft: (\d+)", log)
    print(f"{target}: {runs.group(1) if runs else '?'} inputs, {reached[-1] if reached else '?'} features", flush=True)
    if code == 0:
        return []
    inputs = sorted(broken.iterdir())
    if not inputs:
        return [f"{target}: {reason(log) if code != -1 else 'it hangs'} (without an input)"]
    said = []
    for file in inputs:
        # The smallest input that ends in the same place.
        small = file.with_suffix(".small")
        start(program, target, folder, ["-minimize_crash=1", "-max_total_time=30", f"-exact_artifact_path={small}", *options_of(folder), file], 120)
        kept = small if small.exists() else file
        _, log = start(program, target, folder, [*options_of(folder), kept], 120)
        said.append(f"{target}: {reason(log)}\n    {kept} ({kept.stat().st_size} bytes)")
    return said


def main() -> int:
    parser = argparse.ArgumentParser(description=__doc__, formatter_class=argparse.RawDescriptionHelpFormatter)
    parser.add_argument("targets", nargs="*")
    parser.add_argument("--seconds", type=int, default=60)
    parser.add_argument("--jobs", type=int, default=4)
    parser.add_argument("--program", default="GrizzlyFuzz")
    parser.add_argument("--input", type=Path)
    parser.add_argument("--list", action="store_true")
    options = parser.parse_args()

    program = ROOT / "build" / "asan" / "bin" / "Dev" / (options.program + ".exe")
    if not program.is_file():
        print(f"{program} is not built: cmake --build --preset windows-x64-asan --target {options.program}")
        return 2
    known = subprocess.run([program, "--list"], capture_output=True, text=True, timeout=60).stdout.split()
    if options.list:
        print("\n".join(sorted(known)))
        return 0
    chosen = options.targets or sorted(known)
    if unknown := set(chosen) - set(known):
        print(f"no such target: {', '.join(sorted(unknown))}")
        return 2
    if options.input:
        (WORK / chosen[0] / "broken").mkdir(parents=True, exist_ok=True)
        code, log = start(program, chosen[0], WORK / chosen[0], ["--log", *options_of(WORK / chosen[0]), options.input.resolve()], 120)
        print(log[-12000:])
        return 1 if code else 0

    with ThreadPoolExecutor(options.jobs) as pool:
        found = [line for lines in pool.map(lambda target: search(program, target, options.seconds), chosen) for line in lines]
    print("\n".join(found) if found else f"{len(chosen)} readers, nothing found")
    return 1 if found else 0


if __name__ == "__main__":
    sys.exit(main())
