"""Gates 1-3 of docs/dead-air/vulkan-native/ARCHITECTURE.md, section 10.

  python tools/vulkan_native/gates.py names     no DirectX identifier in src/Layers/Vulkan
  python tools/vulkan_native/gates.py headers   no translation unit of the Vulkan targets reaches a DirectX header
  python tools/vulkan_native/gates.py imports   xrRender_R6.dll imports no DirectX module; the program imports no
                                                renderer module; no module of the engine but the frozen renderers
                                                imports or names a DirectX module
  python tools/vulkan_native/gates.py all

Exit code 1 when a gate fails. The allow-list (gate_allow.txt beside this file) holds what a later wave
removes: lines of "<rule> <path glob>", "#" starts a comment. The glob is a repository path: of a file for
a rule of the names gate, of a translation unit's source for the rule header of the headers gate. It is empty when the work is done, but for the
one translation unit that names dxcapi.h.
"""
import fnmatch
import os
import re
import struct
import subprocess
import sys

REPO = os.path.normpath(os.path.join(os.path.dirname(os.path.abspath(__file__)), "..", ".."))
TREE = os.path.join(REPO, "src", "Layers", "Vulkan")
BUILD = os.path.join(REPO, "build", "ninja-x64")
MODULE = os.path.join(REPO, "bin", "x64", "Release", "xrRender_R6.dll")
PROGRAM = os.path.join(REPO, "bin", "x64", "Release", "xrEngine.exe")
# The frozen renderers: loaded only when a DirectX mode is chosen (or for the fallback).
FROZEN_MODULES = ("xrrender_r4.dll", "xrrender_r5.dll")
# The DirectX modules of gate 4 (modules_gate.py): the engine's modules besides the frozen renderers name none.
ENGINE_FORBIDDEN = ("d3d9.dll", "d3d10.dll", "d3d11.dll", "d3d12.dll", "dxgi.dll", "d3dcompiler_47.dll", "dxil.dll",
                    "dxcore.dll", "nvapi64.dll", "amd_ags_x64.dll", "dstorage.dll")
SOURCE_EXT = (".h", ".hpp", ".inl", ".cpp", ".c", ".cmake", ".txt")

NAME_RULES = [
    ("interface", r"\bI(?:D3D|DXGI)\w+"),
    ("d3d", r"\bD3D(?:9|10|11|12)?_\w+|\bD3D1[012]\w*|\bD3DX\w+|\bD3DFMT_\w+|\bD3DDECL\w+|\bD3D(?:VERTEXELEMENT9|FORMAT|COLOR|MATRIX)\b"),
    ("dxgi", r"\bDXGI_\w+|\bCreateDXGIFactory\w*"),
    # XMS_ (the module system) and XMMWORD (an x86 operand size) are no DirectX math.
    ("math", r"\bDirectX::|\bXM(?!S_|MWORD\b)[A-Z]\w+"),
    ("vendor", r"\bNvAPI_\w+|\bags[A-Z]\w+"),
    ("wic", r"\bIWIC\w+|\bCLSID_WIC\w+"),
    ("com", r"\bComPtr\b|__uuidof\b|\bIID_\w+|\bQueryInterface\b|\bIUnknown\b"),
    ("macro", r"\b(?:USE_DX11|USE_DX10|USE_DX9|USE_OGL|XR_VULKAN|XR_NATIVE|XR_D3D12|XR_D3D11)\b"),
    ("namespace", r"\bxrvk\b|\bxrnative\b|\bxrd3d12\b"),
    ("include", r"#\s*include\s*[<\"][^>\"\n]*(?:d3d|dxgi|directx|wincodec|nvapi|amd_ags|dstorage|dxcapi)[^>\"\n]*[>\"]"),
]
HEADER_RULE = re.compile(
    r"(?i)[\\/](?:d3d\w*\.h|d3dx\w*\.h|dxgi\w*\.h|directx\w*\.(?:h|inl)|wincodec\w*\.h|nvapi\w*\.h|amd_ags\.h|dstorage\w*\.h|"
    r"dxcapi\.h|d3dcompiler\.h|d3d12shader\.h|tracyd3d\w*\.hpp)$")
FORBIDDEN_IMPORTS = ("d3d9.dll", "d3d10.dll", "d3d11.dll", "d3d12.dll", "dxgi.dll", "d3dcompiler_47.dll", "dxcompiler.dll",
                     "dxil.dll", "nvapi64.dll", "amd_ags_x64.dll", "dstorage.dll", "windowscodecs.dll")
STRING = re.compile(r'"(?:\\.|[^"\\\n])*"')
# The translation units of the renderer and of the three libraries of its own.
UNIT_TARGETS = re.compile(r"(?i)/(?:xrRenderPC_R6|xrVulkanCore|xrVulkanShader|xrVulkanImage)\.dir/")
INCLUDE_LINE = re.compile(r'\s*#\s*include\s*[<"]([^>"]+)[>"]')


def allow_list():
    path = os.path.join(os.path.dirname(os.path.abspath(__file__)), "gate_allow.txt")
    rows = []
    if os.path.exists(path):
        for line in open(path, encoding="utf-8"):
            line = line.split("#", 1)[0].strip()
            if line:
                rule, glob = line.split(None, 1)
                rows.append((rule, glob.replace("\\", "/")))
    return rows


def allowed(rows, rule, rel):
    return any(r in (rule, "*") and fnmatch.fnmatch(rel, g) for r, g in rows)


def gate_names():
    if not os.path.isdir(TREE):
        print("names: %s does not exist" % TREE)
        return False
    rows = allow_list()
    rules = [(n, re.compile(p)) for n, p in NAME_RULES]
    found, waived, per_file = {}, {}, {}
    for base, _, files in os.walk(TREE):
        for name in files:
            if not name.lower().endswith(SOURCE_EXT):
                continue
            full = os.path.join(base, name)
            rel = os.path.relpath(full, REPO).replace("\\", "/")
            text = open(full, encoding="utf-8", errors="replace").read()
            # An include line is matched whole; elsewhere string literals do not count.
            plain = "\n".join(l if l.lstrip().startswith("#") else STRING.sub('""', l) for l in text.split("\n"))
            for rule, pattern in rules:
                n = len(pattern.findall(plain))
                if not n:
                    continue
                if allowed(rows, rule, rel):
                    waived[rule] = waived.get(rule, 0) + n
                else:
                    found[rule] = found.get(rule, 0) + n
                    per_file[rel] = per_file.get(rel, 0) + n
    print("names: " + (", ".join("%s %d" % kv for kv in sorted(found.items())) or "clean")
          + ("; waived: " + ", ".join("%s %d" % kv for kv in sorted(waived.items())) if waived else ""))
    for rel, n in sorted(per_file.items(), key=lambda kv: -kv[1])[:15]:
        print("  %5d %s" % (n, rel))
    return not found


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
    rows = allow_list()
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
            if allowed(rows, "header", unit):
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


def gate_imports():
    if not os.path.exists(MODULE):
        print("imports: %s does not exist" % MODULE)
        return False
    names = imports_of(MODULE)
    bad = sorted(set(n for n in names if n in FORBIDDEN_IMPORTS))
    print("imports: %d modules, %s" % (len(set(names)), ", ".join(bad) or "clean"))
    ok = not bad

    # The program loads the renderer modules by name, the chosen one first: it imports none of them, nor DirectX.
    if not os.path.exists(PROGRAM):
        print("imports: %s does not exist" % PROGRAM)
        return False
    names = set(imports_of(PROGRAM))
    bad = sorted(n for n in names if n in FORBIDDEN_IMPORTS or n in FROZEN_MODULES or n == "xrrender_r6.dll")
    print("imports: %s %d modules, %s" % (os.path.basename(PROGRAM), len(names), ", ".join(bad) or "clean"))
    ok = ok and not bad

    # What the process holds on Vulkan whatever the choice - the program and every module of the engine but the
    # frozen renderers - neither imports a DirectX module nor names one to load it at run time (gate 4's rule).
    folder = os.path.dirname(MODULE)
    named = []
    for f in sorted(os.listdir(folder)):
        low = f.lower()
        if not (low.startswith("xr") and low.endswith((".dll", ".exe"))) or low in FROZEN_MODULES:
            continue
        path = os.path.join(folder, f)
        data = open(path, "rb").read().lower()
        hits = sorted(set(n for n in imports_of(path) if n in ENGINE_FORBIDDEN) |
                      set(n for n in ENGINE_FORBIDDEN if n.encode("ascii") in data or n.encode("utf-16-le") in data))
        if hits:
            named.append("%s: %s" % (f, ", ".join(hits)))
    print("imports: engine modules naming DirectX: %s" % ("; ".join(named) or "none"))
    return ok and not named


def main():
    which = sys.argv[1] if len(sys.argv) > 1 else "all"
    gates = {"names": gate_names, "headers": gate_headers, "imports": gate_imports}
    run = list(gates) if which == "all" else [which]
    ok = all([gates[g]() for g in run])
    sys.exit(0 if ok else 1)


if __name__ == "__main__":
    main()
