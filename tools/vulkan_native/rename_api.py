"""Renames the DirectX names of the Vulkan renderer to the project's own (docs/dead-air/vulkan-native/ARCHITECTURE.md
section 5.2), by the table tools/vulkan_native/names.json.

  python tools/vulkan_native/rename_api.py              apply the table to src/Layers/Vulkan
  python tools/vulkan_native/rename_api.py --check      change nothing; exit code 1 when a file would change
  python tools/vulkan_native/rename_api.py --scan       count every identifier of a DirectX pattern, table or not
  python tools/vulkan_native/rename_api.py --alias OUT  write the alias header of the table (stage 1 of task A1)

The files are read as bytes and decoded as latin-1, so any encoding and every line ending is written back as it was.
Identifiers are replaced in code and in comments; string and character literals and the path of an include line are
left alone. A replaced name is written qualified (gvk::Texture2D); a name the table already qualifies is not touched,
so a second run changes nothing. Every identifier that matches a DirectX pattern and is not in the table is reported.
"""
import json
import os
import re
import sys

REPO = os.path.normpath(os.path.join(os.path.dirname(os.path.abspath(__file__)), "..", ".."))
TREE = os.path.join(REPO, "src", "Layers", "Vulkan")
TABLE = os.path.join(os.path.dirname(os.path.abspath(__file__)), "names.json")
# Shader/ and Image/ belong to other tasks, gvk_simd.h is the math task's; the alias and bridge headers name the SDK on purpose.
EXCLUDED = ("Shader/", "Image/", "Core/gvk_simd.h", "Core/gvk_alias.h", "Core/gvk_sdk_bridge.h")
SOURCE_EXT = (".h", ".hpp", ".inl", ".cpp", ".c")

# The patterns of tools/vulkan_native/gates.py, rules interface, d3d, dxgi and com, as identifiers.
DIRECTX = re.compile(
    r"^(?:I(?:D3D|DXGI)\w+|D3D(?:9|10|11|12)?_\w+|D3D1[012]\w*|D3DX\w+|D3DFMT_\w+|D3DDECL\w+|"
    r"D3D(?:VERTEXELEMENT9|FORMAT|COLOR|MATRIX)|DXGI_\w+|CreateDXGIFactory\w*|IID_\w+|D3DFVF_\w+|D3DPT_\w+|"
    r"D3DTADDRESS_\w+|D3DTEXF_\w+|D3DCMP_\w+|D3DBLEND_\w+|D3DBLENDOP_\w+|D3DCULL_\w+|D3DSTENCILOP_\w+|"
    r"D3DCOLORWRITEENABLE_\w+|D3DCLEAR_\w+|D3DLOCK_\w+|D3DUSAGE_\w+|D3DPOOL_\w+|D3DSHADE_\w+|D3DFILL_\w+|"
    r"D3DRS_\w+|D3DTS_\w+|D3DTSS_\w+|D3DSAMP_\w+|D3DMAXUSERCLIPPLANES|D3DLIGHT\w*|D3DMATERIAL\w*|"
    r"D3DCOMPILE_\w+|D3DCompile\w*|D3DReflect\w*|D3DDisassemble\w*|D3DCreateBlob|D3DGetBlobPart|D3DStripShader|"
    r"WKPDID_\w+|D3DVECTOR|D3DRECT|D3DVIEWPORT9|D3DCAPS9|D3DCOLORVALUE|D3DPRIMITIVETYPE|D3DRESOURCETYPE|"
    r"D3DSURFACE_DESC|D3DLOCKED_RECT|D3DXVECTOR\w*|D3DXMATRIX\w*)$")

IDENT = re.compile(rb"[A-Za-z_][A-Za-z0-9_]*")
PPNUM = re.compile(rb"\.?[0-9](?:[eEpP][+-]|[A-Za-z0-9_.'])*")
INCLUDE = re.compile(rb"[ \t]*#[ \t]*include\b[^\n]*")


def load_table():
    data = json.load(open(TABLE, encoding="utf-8"))
    names = {}
    for name, row in data["names"].items():
        names[name] = row
    for name, row in data.get("overrides", {}).items():
        names[name] = row
    return names


def targets(names):
    """(replacement, comment only) of each name, as bytes; None for a name that is listed and replaced by hand."""
    out = {}
    for name, row in names.items():
        target = row.get("gvk")
        out[name.encode("latin-1")] = (target.encode("latin-1"), bool(row.get("comment_only"))) if target else None
    return out


def tokens(text):
    """Yields (start, end, kind) over `text` (bytes); kind is 'id' (an identifier of code), 'cid' (one of a comment),
    'code', 'comment', 'string' or 'include'."""
    i, n = 0, len(text)
    line_start = True
    while i < n:
        c = text[i:i + 1]
        if line_start:
            m = INCLUDE.match(text, i)
            if m:
                yield i, m.end(), "include"
                i = m.end()
                continue
        if c == b"\n":
            line_start = True
            yield i, i + 1, "code"
            i += 1
            continue
        if c in b" \t\r":
            yield i, i + 1, "code"
            i += 1
            continue
        line_start = False
        if text.startswith(b"//", i):
            j = text.find(b"\n", i)
            j = n if j < 0 else j
            yield from comment(text, i, j)
            i = j
            continue
        if text.startswith(b"/*", i):
            j = text.find(b"*/", i + 2)
            j = n if j < 0 else j + 2
            yield from comment(text, i, j)
            i = j
            continue
        m = re.compile(rb'(?:u8|u|U|L)?R"([^()\\ ]{0,16})\(').match(text, i)
        if m:
            close = b")" + m.group(1) + b'"'
            j = text.find(close, m.end())
            j = n if j < 0 else j + len(close)
            yield i, j, "string"
            i = j
            continue
        m = re.compile(rb"(?:u8|u|U|L)?[\"']").match(text, i)
        if m:
            quote = text[m.end() - 1:m.end()]
            j = m.end()
            while j < n and text[j:j + 1] != quote and text[j:j + 1] != b"\n":
                j += 2 if text[j:j + 1] == b"\\" else 1
            j = min(n, j + 1)
            yield i, j, "string"
            i = j
            continue
        m = PPNUM.match(text, i)
        if m:
            yield i, m.end(), "code"
            i = m.end()
            continue
        m = IDENT.match(text, i)
        if m:
            yield i, m.end(), "id"
            i = m.end()
            continue
        yield i, i + 1, "code"
        i += 1


def comment(text, start, end):
    """The identifiers of a comment are renamed too; everything else of it is kept."""
    pos = start
    for m in IDENT.finditer(text, start, end):
        if m.start() > pos:
            yield pos, m.start(), "comment"
        yield m.start(), m.end(), "cid"
        pos = m.end()
    if pos < end:
        yield pos, end, "comment"


def qualified_before(text, start):
    """True when the identifier at `start` is qualified by a named scope (gvk::X, Foo::X); a global ::X is not."""
    j = start
    while j > 0 and text[j - 1:j] in b" \t":
        j -= 1
    if text[max(0, j - 2):j] != b"::":
        return False
    j -= 2
    while j > 0 and text[j - 1:j] in b" \t":
        j -= 1
    return j > 0 and re.match(rb"[A-Za-z0-9_>]", text[j - 1:j]) is not None


def rewrite(text, table, unknown):
    out = []
    pos = 0
    for start, end, kind in tokens(text):
        if kind not in ("id", "cid"):
            continue
        name = text[start:end]
        if name in table:
            row = table[name]
            if row is None or (row[1] and kind == "id") or qualified_before(text, start):
                continue
            out.append(text[pos:start])
            out.append(row[0])
            pos = end
        elif DIRECTX.match(name.decode("latin-1")):
            unknown[name] = unknown.get(name, 0) + 1
    out.append(text[pos:])
    return b"".join(out)


def files():
    for base, _, names in os.walk(TREE):
        for name in sorted(names):
            if not name.lower().endswith(SOURCE_EXT):
                continue
            full = os.path.join(base, name)
            rel = os.path.relpath(full, TREE).replace("\\", "/")
            if rel.startswith(EXCLUDED):
                continue
            yield full, rel


def scan():
    counts = {}
    for full, _ in files():
        text = open(full, "rb").read()
        for start, end, kind in tokens(text):
            if kind in ("id", "cid"):
                name = text[start:end].decode("latin-1")
                if DIRECTX.match(name):
                    counts[name] = counts.get(name, 0) + 1
    for name, n in sorted(counts.items()):
        print("%6d %s" % (n, name))


def alias_header(path, names):
    """The stage-1 header of task A1: every gvk name an alias of the DirectX name it replaces."""
    seen = {}
    for name, row in sorted(names.items()):
        target = row.get("gvk") or ""
        if not target.startswith("gvk::") or row.get("tree") or row["kind"] in ("class", "word", "sdk", "removed"):
            continue
        short = target[len("gvk::"):]
        # A folded interface is the version the core implements (the system factory: the newest the code names).
        version = int(re.search(r"(\d*)$", name).group(1) or 0) if row["kind"] == "interface" else 0
        version = {"ID3D11DeviceContext": 99, "ID3D11Device": 99, "IDXGISwapChain1": 99}.get(name, version)
        if short not in seen or version > seen[short][2]:
            seen[short] = (name, row["kind"], version)
    lines = ["// Copyright (c) 2026 Grizzly", "// Released under the MIT licence, see License.txt", "//",
             "// Stage 1 of task A1: the gvk names as aliases of the DirectX names they replace, so the build after",
             "// the rename is the build before it. Written by tools/vulkan_native/rename_api.py --alias from names.json;",
             "// stage 2 replaces it with the project's own definitions.",
             "#pragma once", "", "#include <d3d11_4.h>", "#include <dxgi1_6.h>", "#include <d3d12.h>",
             "#include <d3d9.h>", "#include <d3dcompiler.h>", "", "namespace gvk", "{"]
    for short, (name, kind, _) in sorted(seen.items(), key=lambda kv: (kv[1][1], kv[0])):
        if kind in ("interface", "struct", "enum", "type"):
            lines.append("using %s = ::%s;" % (short, name))
        elif kind in ("enumerator", "constant"):
            lines.append("inline constexpr auto %s = %s;" % (short, name))
        elif kind == "function":
            lines.append("using ::%s;" % name)
            lines.append("inline constexpr auto& %s = ::%s;" % (short, name))
        elif kind == "macro":
            if name == "D3DDECL_END":
                lines.append("constexpr ::D3DVERTEXELEMENT9 %s() { return D3DDECL_END(); }" % short)
            elif name.startswith("D3DCOLOR_"):
                lines.append("constexpr ::D3DCOLOR %s(unsigned a, unsigned b, unsigned c, unsigned d) "
                             "{ return %s(a, b, c, d); }" % (short, name))
            else:
                lines.append("constexpr ::DWORD %s(::DWORD index) { return %s(index); }" % (short, name))
    lines += ["} // namespace gvk", ""]
    open(path, "wb").write("\n".join(lines).encode("latin-1"))


def main():
    args = sys.argv[1:]
    if "--scan" in args:
        scan()
        return
    names = load_table()
    if "--alias" in args:
        alias_header(args[args.index("--alias") + 1], names)
        return
    check = "--check" in args
    table = targets(names)
    unknown, changed = {}, []
    for full, rel in files():
        text = open(full, "rb").read()
        new = rewrite(text, table, unknown)
        if new != text:
            changed.append(rel)
            if not check:
                open(full, "wb").write(new)
    print("%s %d files" % ("would change" if check else "changed", len(changed)))
    if unknown:
        print("not in the table: %d names, %d uses" % (len(unknown), sum(unknown.values())))
        for name, n in sorted(unknown.items(), key=lambda kv: -kv[1])[:40]:
            print("  %5d %s" % (n, name.decode("latin-1")))
    sys.exit(1 if (check and changed) else 0)


if __name__ == "__main__":
    main()
