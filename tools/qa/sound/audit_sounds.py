# Copyright (c) 2026 Grizzly
# Released under the MIT licence, see License.txt
"""GrizzlySound audit over every sound of a game, a share of them for each processor.

    python tools/qa/sound/audit_sounds.py <folder of GrizzlySound> <fsgame.ltx> <folder of the tables> [--all]

Prints the sounds that are off their rule, or every sound with --all, and how many there are of each rule. Exit code 1 when a
sound is off its rule.
"""
import argparse
import collections
import concurrent.futures
import os
import pathlib
import subprocess
import sys


def main():
    ap = argparse.ArgumentParser(description=__doc__, formatter_class=argparse.RawDescriptionHelpFormatter)
    ap.add_argument("bin", type=pathlib.Path)
    ap.add_argument("game")
    ap.add_argument("tables")
    ap.add_argument("--all", action="store_true")
    ap.add_argument("--jobs", type=int, default=max((os.cpu_count() or 4) - 2, 1))
    args = ap.parse_args()

    def share(i):
        command = [str(args.bin / "GrizzlySound"), "audit", "--game", args.game, "--tables", args.tables, "--share", f"{i}/{args.jobs}"]
        return subprocess.run(command, capture_output=True, text=True, encoding="cp1251", errors="replace")

    with concurrent.futures.ThreadPoolExecutor(args.jobs) as pool:
        shares = list(pool.map(share, range(args.jobs)))
    if broken := next((s for s in shares if s.returncode not in (0, 1)), None):
        sys.exit(f"GrizzlySound ended with {broken.returncode}\n{broken.stdout[-600:]}{broken.stderr[-600:]}")
    head = shares[0].stdout.splitlines()[0]
    rows = sorted(line.split("\t") for s in shares for line in s.stdout.splitlines()[1:] if "\t" in line)
    # A sound of silence is of nobody's rule.
    wrong = [row for row in rows if row[-1] not in ("", "silent")]
    print(head)
    for row in rows if args.all else wrong:
        print("\t".join(row))
    of_rule = collections.Counter(row[1] for row in rows)
    off = collections.Counter(row[1] for row in wrong)
    for rule, count in sorted(of_rule.items()):
        print(f"{rule or '(none)':18} {count:6} sounds, {off[rule]} off it")
    print(f"{len(rows)} sounds, {len(wrong)} off their rule")
    return 1 if wrong or not rows else 0


if __name__ == "__main__":
    sys.exit(main())
