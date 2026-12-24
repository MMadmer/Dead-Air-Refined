"""Names the stack of a crash report from the symbols of the build that crashed.

    python tools/qa/name_report_stack.py <report.zip | report.json> [--bin <folder with the programs and their .pdb>]

A crash report (`appdata\\session_reports\\dar-report-crash-*.zip`) holds its stack as modules and offsets, and what tells
one build of a module from another (`report.json`, `stack` and `modules`). Each frame of a module of the game is named -
function, file, line - by the program the report means: one of a release (`artifacts\\symbols`, tools/package/release.py)
or the last one built (`bin\\x64\\Release` of this repository unless `--bin` says another).
"""
import argparse
import ctypes
import json
import sys
import zipfile
from ctypes import wintypes
from pathlib import Path

ROOT = Path(__file__).resolve().parents[2]
sys.path[:0] = [str(ROOT / "tools"), str(ROOT / "tools/package")]
import pe  # noqa: E402
import release  # noqa: E402

MAX_NAME = 1024


class SymbolInfo(ctypes.Structure):
    _fields_ = [
        ("SizeOfStruct", wintypes.ULONG), ("TypeIndex", wintypes.ULONG), ("Reserved", ctypes.c_ulonglong * 2),
        ("Index", wintypes.ULONG), ("Size", wintypes.ULONG), ("ModBase", ctypes.c_ulonglong),
        ("Flags", wintypes.ULONG), ("Value", ctypes.c_ulonglong), ("Address", ctypes.c_ulonglong),
        ("Register", wintypes.ULONG), ("Scope", wintypes.ULONG), ("Tag", wintypes.ULONG),
        ("NameLen", wintypes.ULONG), ("MaxNameLen", wintypes.ULONG), ("Name", ctypes.c_wchar * MAX_NAME),
    ]


class LineInfo(ctypes.Structure):
    _fields_ = [
        ("SizeOfStruct", wintypes.DWORD), ("Key", ctypes.c_void_p), ("LineNumber", wintypes.DWORD),
        ("FileName", ctypes.c_wchar_p), ("Address", ctypes.c_ulonglong),
    ]


def report_of(path):
    if path.lower().endswith(".zip"):
        with zipfile.ZipFile(path) as z:
            report = json.loads(z.read("report.json").decode("utf-8"))
    else:
        with open(path, encoding="utf-8") as f:
            report = json.load(f)
    return ([(f.get("module", ""), int(str(f.get("rva", "0")), 16)) for f in report.get("stack", [])],
            {module["name"]: module["timestamp"] for module in report.get("modules", [])})


def program_of(name, stamp, folder):
    """The program a report means - (its path, the folder of its symbols) - or None."""
    for path in [folder / name, *(release.STORE / name).glob(f"{stamp:08X}*/{name}")]:
        if path.is_file() and (program := pe.Program(path)).stamp == stamp and program.symbols():
            return path, path.parent if path.parent == folder else release.kept(program)[1].parent
    return None


def main():
    parser = argparse.ArgumentParser(description=__doc__, formatter_class=argparse.RawDescriptionHelpFormatter)
    parser.add_argument("report")
    parser.add_argument("--bin", type=Path, default=ROOT / "bin/x64/Release")
    args = parser.parse_args()
    stack, stamps = report_of(args.report)
    programs = {name: program_of(name, stamps.get(name, 0), args.bin) for name in {name for name, _ in stack}}

    dbghelp = ctypes.WinDLL("dbghelp", use_last_error=True)
    kernel32 = ctypes.WinDLL("kernel32", use_last_error=True)
    kernel32.GetCurrentProcess.restype = wintypes.HANDLE
    dbghelp.SymInitializeW.argtypes = [wintypes.HANDLE, wintypes.LPCWSTR, wintypes.BOOL]
    dbghelp.SymLoadModuleExW.argtypes = [wintypes.HANDLE, wintypes.HANDLE, wintypes.LPCWSTR, wintypes.LPCWSTR,
                                         ctypes.c_ulonglong, wintypes.DWORD, ctypes.c_void_p, wintypes.DWORD]
    dbghelp.SymLoadModuleExW.restype = ctypes.c_ulonglong
    dbghelp.SymFromAddrW.argtypes = [wintypes.HANDLE, ctypes.c_ulonglong, ctypes.POINTER(ctypes.c_ulonglong),
                                     ctypes.POINTER(SymbolInfo)]
    dbghelp.SymGetLineFromAddrW64.argtypes = [wintypes.HANDLE, ctypes.c_ulonglong, ctypes.POINTER(wintypes.DWORD),
                                              ctypes.POINTER(LineInfo)]
    process = kernel32.GetCurrentProcess()
    # lines, and names without their decoration
    dbghelp.SymSetOptions(0x10 | 0x2)
    folders = ";".join(sorted({str(program[1]) for program in programs.values() if program}))
    if not dbghelp.SymInitializeW(process, folders, False):
        sys.exit("The symbols could not be opened: dbghelp refused " + folders)

    bases, next_base = {}, 0x10000000
    for module, rva in stack:
        if module not in bases:
            program = programs[module]
            bases[module] = dbghelp.SymLoadModuleExW(process, None, str(program[0]), None, next_base, 0, None, 0) if program else 0
            next_base += 0x10000000
        base = bases[module]
        if not base:
            print(f"{module}+{rva:#x}")
            continue
        info = SymbolInfo()
        # the size of the structure as dbghelp declares it, with a name of one character
        info.SizeOfStruct = 88
        info.MaxNameLen = MAX_NAME - 1
        moved = ctypes.c_ulonglong(0)
        name = info.Name if dbghelp.SymFromAddrW(process, base + rva, ctypes.byref(moved), ctypes.byref(info)) else "?"
        line = LineInfo()
        line.SizeOfStruct = ctypes.sizeof(LineInfo)
        column = wintypes.DWORD(0)
        where = ""
        if dbghelp.SymGetLineFromAddrW64(process, base + rva, ctypes.byref(column), ctypes.byref(line)):
            where = f"  {line.FileName}:{line.LineNumber}"
        print(f"{module}+{rva:#x}  {name}{where}")
    if not any(bases.values()):
        sys.exit(f"No program of this report is in {args.bin} or in {release.STORE}.")


if __name__ == "__main__":
    main()
