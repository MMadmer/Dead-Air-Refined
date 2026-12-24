# Copyright (c) 2026 Grizzly
# Released under the MIT licence, see License.txt
"""The engine's own LuaJIT reads every script of the repository: a typing error is found here and not on the level that
first runs the script.

    python tools/check/lua_syntax.py [file ...]

Without files: every .script, .lua and shader script (.s) git knows. Exit code 1 when one does not parse.
"""
import subprocess
import sys
from pathlib import Path

ROOT = Path(__file__).resolve().parents[2]
sys.path.insert(0, str(ROOT / "tools/nq"))
import run_lua  # noqa: E402


def main():
    names = sys.argv[1:] or subprocess.run(
        ["git", "ls-files", "-z", "--", "*.script", "*.lua", "*.s"], cwd=ROOT, capture_output=True, text=True,
        encoding="utf-8", check=True).stdout.split("\0")[:-1]
    lua, _ = run_lua.load_lua()
    wrong = 0
    for name in names:
        state = lua.luaL_newstate()
        if lua._loadfile(state, str((ROOT / name).resolve()).encode()):
            wrong += 1
            print(f"{name}: {run_lua.lua_error(lua, state)}")
        lua.lua_close(state)
    print(f"{len(names)} scripts, {wrong} do not parse")
    return 1 if wrong else 0


if __name__ == "__main__":
    sys.stdout.reconfigure(encoding="utf-8", errors="replace")
    sys.exit(main())
