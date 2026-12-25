"""Gate 4 of docs/dead-air/vulkan-native/ARCHITECTURE.md, section 10: modules at run time.

  python tools/vulkan_native/modules_gate.py --pid <process id> [--engine <folder>]

Lists the DirectX modules the running process holds and says who brought each: the loaded modules whose
import or delay-import table names it, and the engine's own modules whose bytes hold its file name (a
module loaded by name at run time). The gate fails when a module of the engine does either, but for what
the SDL inside it loads; a vendor library, the graphics driver or Windows may load what they like.

--engine is the folder the engine's modules were loaded from (the process's own folder by default).
Exit code 1 when the gate fails.
"""
import argparse
import ctypes
import fnmatch
import os
import sys
from ctypes import wintypes

sys.path.insert(0, os.path.dirname(os.path.abspath(__file__)))
from gates import imports_of  # noqa: E402

DIRECTX = ("d3d8*.dll", "d3d9*.dll", "d3d10*.dll", "d3d11*.dll", "d3d12*.dll", "dxgi.dll", "d3dcompiler_*.dll", "dxil.dll",
           "dxcore.dll", "d3dx*.dll", "dstorage*.dll", "amd_ags_x64.dll")
# Libraries of other vendors shipped beside the engine: they answer for their own imports.
VENDOR = ("sl.*.dll", "nvngx*.dll", "nvlowlatencyvk.dll", "amd_fidelityfx*.dll", "ffx_*.dll", "libxess*.dll", "libxell*.dll",
          "igxess*.dll", "dxcompiler.dll", "openal*.dll", "sdl*.dll", "steam*.dll", "gfsdk*.dll", "nvtt*.dll")

# SDL is linked into the engine and loads it by name: Windows tells the HDR state of a display through it alone.
OF_SDL = ("dxgi.dll",)

PROCESS_QUERY_INFORMATION = 0x0400
PROCESS_VM_READ = 0x0010
LIST_MODULES_ALL = 3


def modules_of(pid):
    kernel = ctypes.WinDLL("kernel32", use_last_error=True)
    psapi = ctypes.WinDLL("psapi", use_last_error=True)
    kernel.OpenProcess.restype = wintypes.HANDLE
    process = kernel.OpenProcess(PROCESS_QUERY_INFORMATION | PROCESS_VM_READ, False, pid)
    if not process:
        raise OSError("process %d cannot be opened (error %d)" % (pid, ctypes.get_last_error()))
    try:
        handles = (wintypes.HMODULE * 4096)()
        needed = wintypes.DWORD()
        psapi.EnumProcessModulesEx.argtypes = [wintypes.HANDLE, ctypes.c_void_p, wintypes.DWORD, ctypes.POINTER(wintypes.DWORD),
                                               wintypes.DWORD]
        if not psapi.EnumProcessModulesEx(process, handles, ctypes.sizeof(handles), ctypes.byref(needed), LIST_MODULES_ALL):
            raise OSError("the module list cannot be read (error %d)" % ctypes.get_last_error())
        psapi.GetModuleFileNameExW.argtypes = [wintypes.HANDLE, wintypes.HMODULE, wintypes.LPWSTR, wintypes.DWORD]
        paths = []
        name = ctypes.create_unicode_buffer(1024)
        for i in range(needed.value // ctypes.sizeof(wintypes.HMODULE)):
            if psapi.GetModuleFileNameExW(process, handles[i], name, 1024):
                paths.append(name.value)
        return paths
    finally:
        kernel.CloseHandle(process)


def matches(name, patterns):
    return any(fnmatch.fnmatch(name, p) for p in patterns)


def names_in_bytes(path, wanted):
    data = open(path, "rb").read().lower()
    found = []
    for name in wanted:
        stem = name.encode("ascii")
        if stem in data or stem.decode("ascii").encode("utf-16-le") in data:
            found.append(name)
    return found


def main():
    ap = argparse.ArgumentParser(description=__doc__, formatter_class=argparse.RawDescriptionHelpFormatter)
    ap.add_argument("--pid", type=int, required=True)
    ap.add_argument("--engine")
    args = ap.parse_args()

    paths = modules_of(args.pid)
    if not paths:
        print("modules: the process holds no module")
        return 1
    engine = os.path.normcase(os.path.abspath(args.engine or os.path.dirname(paths[0])))
    loaded = {os.path.basename(p).lower(): p for p in paths}
    directx = sorted(n for n in loaded if matches(n, DIRECTX))

    def own(path):
        return os.path.normcase(os.path.abspath(path)).startswith(engine + os.sep) and not matches(os.path.basename(path).lower(),
                                                                                                    VENDOR)

    engine_modules = [p for p in paths if own(p)]
    print("modules: %d loaded, %d of the engine, %d of DirectX" % (len(paths), len(engine_modules), len(directx)))

    imports = {}
    for p in paths:
        try:
            imports[p] = set(imports_of(p))
        except (OSError, ValueError, IndexError, ctypes.ArgumentError):
            imports[p] = set()
        except Exception:
            imports[p] = set()

    failed = False
    for name in directx:
        importers = sorted(os.path.basename(p) for p in paths if name in imports[p])
        by_engine = sorted(os.path.basename(p) for p in engine_modules if name in imports[p])
        named = sorted(os.path.basename(p) for p in engine_modules if names_in_bytes(p, [name]) and name not in imports[p])
        verdict = "FAIL" if by_engine or (named and name not in OF_SDL) else "ok"
        failed = failed or verdict == "FAIL"
        print("  %-22s %-4s imported by: %s" % (name, verdict, ", ".join(importers[:8]) or "nobody (loaded by name)"))
        if by_engine:
            print("  %-22s      the engine's importers: %s" % ("", ", ".join(by_engine)))
        if named:
            print("  %-22s      named in the engine's: %s%s" % ("", ", ".join(named), " (SDL)" if name in OF_SDL else ""))
    print("modules: %s" % ("FAIL" if failed else "PASS"))
    return 1 if failed else 0


if __name__ == "__main__":
    sys.exit(main())
