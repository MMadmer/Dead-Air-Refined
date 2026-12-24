# Copyright (c) 2026 Grizzly
# Released under the MIT licence, see License.txt
"""Every revision this commit pins is on the server of its submodule, and none of them waits for a file of patches/: a clone of
the repository gets the sources it builds of.

    python tools/check/submodules.py

Asked the way a clone asks, from an empty repository, and only for the commit itself. Exit code 1 when a server lacks one or a patch is left.
"""
import subprocess
import sys
import tempfile
from concurrent.futures import ThreadPoolExecutor
from pathlib import Path

ROOT = Path(__file__).resolve().parents[2]


def git(folder, *arguments):
    """What git printed, or None."""
    done = subprocess.run(["git", "-C", str(folder), *arguments], capture_output=True, text=True, encoding="utf-8", errors="replace")
    return done.stdout.strip() if done.returncode == 0 else None


def pinned(folder, commit):
    """(path, address, commit) of every submodule of a commit."""
    config = ["config", f"--blob={commit}:.gitmodules"]
    for line in (git(folder, *config, "--get-regexp", r"\.path$") or "").splitlines():
        key, path = line.split(" ", 1)
        address = git(folder, *config, "--get", key.removesuffix("path") + "url")
        yield path, address, git(folder, "rev-parse", f"{commit}:{path}")


def ask(row, inside=""):
    """A line for the submodule and for every one inside it: (path, whether its server has the revision, what it is)."""
    path, address, commit = row
    with tempfile.TemporaryDirectory() as folder:
        git(folder, "init", "--quiet", "--bare")
        git(folder, "remote", "add", "origin", address)
        # The commit alone; what is read of it afterwards comes by itself.
        if git(folder, "fetch", "--quiet", "--depth", "1", "--filter=tree:0", "origin", commit) is None:
            return [(inside + path, False, f"{address} {commit}")]
        found = [(inside + path, True, commit)]
        for nested in list(pinned(folder, commit)):
            found += ask(nested, f"{inside}{path}/")
        return found


def main():
    with ThreadPoolExecutor(8) as pool:
        rows = [row for found in pool.map(ask, pinned(ROOT, "HEAD")) for row in found]
    wrong = [f"{path}: the server has no such revision, push it: {what}" for path, there, what in rows if not there]
    wrong += [f"{path}: a clone does not have it applied, commit it to the branch of its library"
              for path in (git(ROOT, "ls-tree", "-r", "--name-only", "HEAD", "patches/") or "").splitlines()]
    print("\n".join(wrong + [f"{len(rows)} submodules, {len(wrong)} things nobody else has"]))
    return 1 if wrong or not rows else 0


if __name__ == "__main__":
    sys.exit(main())
