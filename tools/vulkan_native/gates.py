"""Gates 2 and 3 of docs/dead-air/vulkan-native/ARCHITECTURE.md, section 10.

  python tools/vulkan_native/gates.py headers   no translation unit of the Vulkan targets reaches a DirectX header
  python tools/vulkan_native/gates.py imports   the engine's program and library import and name no DirectX module
  python tools/vulkan_native/gates.py all

Gate 1, the names in the sources, is tools/check/layers.py. Exit code 1 when a gate fails.
"""
import os
import re
import struct
import subprocess
import sys

REPO = os.path.normpath(os.path.join(os.path.dirname(os.path.abspath(__file__)), "..", ".."))
BUILD = os.path.join(REPO, "build", "ninja-x64")
PROGRAM = os.path.join(REPO, "bin", "x64", "Release", "xrEngine.exe")
# The DirectX modules of gate 4 (modules_gate.py): the engine's modules name none. NVIDIA's driver interface
# (nvapi64.dll) is no DirectX: DLSS frame generation loads it to tell the GeForce RTX it unlocks.
ENGINE_FORBIDDEN = ("d3d9.dll", "d3d10.dll", "d3d11.dll", "d3d12.dll", "dxgi.dll", "d3dcompiler_47.dll", "dxil.dll",
                    "dxcore.dll", "amd_ags_x64.dll", "dstorage.dll")

HEADER_RULE = re.compile(
    r"(?i)[\\/](?:d3d\w*\.h|d3dx\w*\.h|dxgi\w*\.h|directx\w*\.(?:h|inl)|wincodec\w*\.h|nvapi\w*\.h|amd_ags\.h|dstorage\w*\.h|"
    r"dxcapi\.h|d3dcompiler\.h|d3d12shader\.h)$")
FORBIDDEN_IMPORTS = ("d3d9.dll", "d3d10.dll", "d3d11.dll", "d3d12.dll", "dxgi.dll", "d3dcompiler_47.dll", "dxcompiler.dll",
                     "dxil.dll", "nvapi64.dll", "amd_ags_x64.dll", "dstorage.dll", "windowscodecs.dll")
# The translation units of the renderer and of the three libraries of its own.
UNIT_TARGETS = re.compile(r"(?i)/(?:xrRender|xrVulkanCore|xrVulkanShader|xrVulkanImage)\.dir/")
INCLUDE_LINE = re.compile(r'\s*#\s*include\s*[<"]([^>"]+)[>"]')
# The shader compiler's interface is COM, the first picture is read by the system's own decoder, and DLSS frame generation
# asks NVIDIA which card it has.
MAY_REACH = {"src/Layers/Vulkan/Shader/gvk_shader_compile.cpp", "src/Layers/Vulkan/Core/gvk_loading.cpp",
             "src/Layers/Vulkan/Deferred/da_streamline.cpp"}


def ninja_path():
    cache = os.path.join(BUILD, "CMakeCache.txt")
    for line in open(cache, encoding="utf-8", errors="replace"):
        if line.startswith("CMAKE_MAKE_PROGRAM"):
            return line.split("=", 1)[1].strip()
    return "ninja"


def unit_source(obj):
    """The source of an object file of ninja's deps (repository-relative), or the object itself for a generated one."""
    m = re.match(r"(.*?)/CMakeFiles/[^/]+\.dir/[^/]+/(.+)\.obj$", obj)
    if m and not m.group(2).startswith("cmake_pch"):
        return m.group(1) + "/" + m.group(2)
    return obj


def include_lines(path, cache):
    """The names a file includes, read from its text: ninja records no header of the system's folders, so a
    Windows SDK header is found here, by the include line of the project's file that names it."""
    if path not in cache:
        names = []
        try:
            for line in open(path, encoding="utf-8", errors="replace"):
                m = INCLUDE_LINE.match(line)
                if m:
                    names.append(m.group(1).replace("\\", "/"))
        except OSError:
            pass
        cache[path] = names
    return cache[path]


def gate_headers():
    out = subprocess.run([ninja_path(), "-C", BUILD, "-t", "deps"], capture_output=True, text=True, errors="replace").stdout
    units = {}
    unit = None
    for line in out.split("\n"):
        if line and not line.startswith(" "):
            obj = line.split(":", 1)[0].replace("\\", "/")
            unit = unit_source(obj) if UNIT_TARGETS.search("/" + obj) else None
            if unit:
                units[unit] = [os.path.join(REPO, unit) if not unit.endswith(".obj") else None]
        elif unit and line.strip():
            dep = line.strip()
            units[unit].append(dep if os.path.isabs(dep) else os.path.normpath(os.path.join(BUILD, dep)))
    bad, waived, cache = {}, 0, {}
    for unit, files in units.items():
        found = set()
        for path in filter(None, files):
            if HEADER_RULE.search(path.replace("\\", "/")):
                found.add(os.path.basename(path).lower())
            for name in include_lines(path, cache):
                if HEADER_RULE.search("/" + name):
                    found.add(os.path.basename(name).lower())
        for header in found:
            if unit in MAY_REACH:
                waived += 1
            else:
                bad.setdefault(header, set()).add(unit)
    print("headers: %d translation units, %s%s" % (
        len(units), ", ".join("%s in %d" % (h, len(t)) for h, t in sorted(bad.items())) or "clean",
        "; waived %d" % waived if waived else ""))
    for header, targets in sorted(bad.items()):
        for t in sorted(targets)[:3]:
            print("  %s <- %s" % (header, t))
    return len(units) > 0 and not bad


def imports_of(path):
    data = open(path, "rb").read()
    pe = struct.unpack_from("<I", data, 0x3C)[0]
    sections_n = struct.unpack_from("<H", data, pe + 6)[0]
    opt = pe + 24
    opt_size = struct.unpack_from("<H", data, pe + 20)[0]
    dirs = opt + (112 if struct.unpack_from("<H", data, opt)[0] == 0x20B else 96)
    sections = [struct.unpack_from("<8sIIII", data, opt + opt_size + 40 * i) for i in range(sections_n)]

    def offset(rva):
        for _, vsize, vaddr, rsize, raw in sections:
            if vaddr <= rva < vaddr + max(vsize, rsize):
                return rva - vaddr + raw
        return None

    def name_at(rva):
        o = offset(rva)
        return data[o:data.index(b"\0", o)].decode("ascii", "replace").lower() if o is not None else "?"

    names = []
    # Directory 1: imports (20-byte rows, name at +12). Directory 13: delay imports (32-byte rows, name at +4).
    for index, row, name_off in ((1, 20, 12), (13, 32, 4)):
        rva = struct.unpack_from("<I", data, dirs + 8 * index)[0]
        o = offset(rva) if rva else None
        while o is not None:
            name_rva = struct.unpack_from("<I", data, o + name_off)[0]
            if not name_rva:
                break
            names.append(name_at(name_rva))
            o += row
    return names


# What SDL, linked into the program, has of its own: it asks DXGI for the colour a display can show and can load Direct3D 9
# for a caller that wants its adapter number, which nobody here is.
SDL_NAMES = {"dxgi.dll": 2, "d3d9.dll": 1}


def names_in(data, name):
    return data.count(name.encode("ascii")) + data.count(name.encode("utf-16-le"))


def gate_imports():
    if not os.path.exists(PROGRAM):
        print("imports: %s does not exist" % PROGRAM)
        return False
    names = set(imports_of(PROGRAM))
    bad = sorted(n for n in names if n in FORBIDDEN_IMPORTS)
    print("imports: %d modules, %s" % (len(names), ", ".join(bad) or "clean"))
    ok = not bad

    # What the process holds - the program and the engine's library - neither imports a DirectX module
    # nor names one to load it at run time (gate 4's rule).
    folder = os.path.dirname(PROGRAM)
    named = []
    for f in sorted(os.listdir(folder)):
        low = f.lower()
        if not (low.startswith("xr") and low.endswith((".dll", ".exe"))):
            continue
        path = os.path.join(folder, f)
        data = open(path, "rb").read().lower()
        hits = sorted(set(n for n in imports_of(path) if n in ENGINE_FORBIDDEN) |
                      set(n for n in ENGINE_FORBIDDEN if names_in(data, n) > SDL_NAMES.get(n, 0)))
        if hits:
            named.append("%s: %s" % (f, ", ".join(hits)))
    print("imports: engine modules naming DirectX: %s" % ("; ".join(named) or "none"))
    return ok and not named


def main():
    which = sys.argv[1] if len(sys.argv) > 1 else "all"
    gates = {"headers": gate_headers, "imports": gate_imports}
    run = list(gates) if which == "all" else [which]
    ok = all([gates[g]() for g in run])
    sys.exit(0 if ok else 1)


if __name__ == "__main__":
    main()
