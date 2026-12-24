"""Writes the public headers of the Vulkan core (docs/dead-air/vulkan-native/ARCHITECTURE.md section 5.2) from the table
tools/vulkan_native/names.json and the SDK definitions the table names.

  python tools/vulkan_native/gen_gvk.py probe  SDK.pkl OUT.cpp       a program that prints the SDK's values
  python tools/vulkan_native/gen_gvk.py write  SDK.pkl VALUES.txt    writes src/Layers/Vulkan/Core/gvk_*.h
  python tools/vulkan_native/gen_gvk.py verify SDK.pkl OUT.cpp       a translation unit that holds the headers to the SDK

SDK.pkl holds the Windows SDK definitions (structures with their fields, enumerations with their values, interfaces
with their methods in vtable order). VALUES.txt is the output of the probe program, compiled against the Windows SDK:
every enumerator and constant with its value and type. The verify unit, compiled against the SDK and the written
headers, asserts every value, every structure's size and alignment and every field's offset. The SDK is read once,
here; nothing in the Vulkan targets includes it.
"""
import json
import os
import pickle
import re
import sys

REPO = os.path.normpath(os.path.join(os.path.dirname(os.path.abspath(__file__)), "..", ".."))
CORE = os.path.join(REPO, "src", "Layers", "Vulkan", "Core")
TABLE = os.path.join(os.path.dirname(os.path.abspath(__file__)), "names.json")
HEADER = ["// Copyright (c) 2026 Grizzly", "// Released under the MIT licence, see License.txt"]
GENERATED = "// Written by tools/vulkan_native/gen_gvk.py from names.json; values and layouts are the Windows SDK's."

PREFIXES = ("D3D11_1_", "D3D11_", "D3D10_", "D3D12_", "D3D_", "DXGI_")
# The vertex vocabulary of Direct3D 9 (gvk_vertex.h).
VERTEX = re.compile(r"^(?:D3DDECL\w*|D3DFVF_\w+|D3DFMT_\w+|_?D3DFORMAT|D3DVERTEXELEMENT9|D3DCOLOR\w*|MAXD3DDECL\w*)$")
# What the system's adapter, output and factory objects take: aliases of the SDK until those objects are replaced.
SYSTEM = {"DXGI_ADAPTER_DESC1", "DXGI_OUTPUT_DESC", "DXGI_GAMMA_CONTROL", "DXGI_GAMMA_CONTROL_CAPABILITIES", "DXGI_RGB",
          "DXGI_FEATURE_PRESENT_ALLOW_TEARING"}
WINDOWS_TYPES = {"UINT", "INT", "FLOAT", "BOOL", "BYTE", "WORD", "DWORD", "LONG", "ULONG", "UINT8", "UINT16", "UINT64",
                 "INT64", "SIZE_T", "LPCSTR", "LPCWSTR", "LPSTR", "HANDLE", "HWND", "HMONITOR", "RECT", "LUID", "GUID",
                 "LARGE_INTEGER", "WCHAR", "CHAR", "void", "HRESULT", "USHORT", "UCHAR"}


def pascal(s):
    out = []
    for part in s.split("_"):
        if not part:
            continue
        w, prev_digit = part[0].upper(), part[0].isdigit()
        for ch in part[1:]:
            w += ch.upper() if prev_digit else ch.lower()
            prev_digit = ch.isdigit()
        out.append(w)
    return "".join(out)


def strip_prefix(n):
    for p in PREFIXES:
        if n.startswith(p):
            return n[len(p):]
    return n[3:] if n.startswith("D3D") else n


class Model:
    def __init__(self, sdk_path):
        self.sdk = pickle.load(open(sdk_path, "rb"))
        data = json.load(open(TABLE, encoding="utf-8"))
        self.rows = dict(data["names"])
        self.rows.update(data.get("overrides", {}))
        # SDK name -> gvk short name, for every row the generator defines.
        self.short, kinds = {}, {}
        for name, row in sorted(self.rows.items()):
            target = row.get("gvk") or ""
            if not target.startswith("gvk::") or row["kind"] in ("interface", "class", "word", "sdk", "removed"):
                continue
            src = row.get("alias_of") or name
            m = re.match(r"alias of (\w+)$", row.get("why") or "")
            if src not in self.sdk and m:
                src = m.group(1)
            if src not in self.sdk and re.match(r"DXGI_(?:ERROR|STATUS)_", src):
                # Result codes of winerror.h.
                self.sdk[src] = {"kind": "define", "value": "_HRESULT_TYPEDEF_", "file": "winerror.h"}
            if src not in self.short:
                self.short[src] = target[len("gvk::"):]
                kinds[src] = row["kind"]
        for src in EXTRA:
            if src not in self.short:
                self.short[src] = strip_prefix(src).replace("_D3DCOLOR", "_COLOR")
                kinds[src] = self.sdk[src]["kind"]
        self.enums, self.structs, self.typedefs, self.constants, self.macros = {}, {}, {}, {}, {}
        for src, short in self.short.items():
            d = self.sdk.get(src)
            kind = kinds[src]
            if kind == "macro" or kind == "function":
                self.macros[src] = short
            elif d is None:
                raise SystemExit("not in the SDK definitions: " + src)
            elif d["kind"] == "enumerator":
                self.need_enum(d["enum"])
            elif d["kind"] == "enum":
                self.need_enum(src)
            elif d["kind"] == "struct":
                self.need_struct(src)
            elif d["kind"] == "typedef":
                self.typedefs[src] = short
                self.need_type(d["of"])
            elif d["kind"] in ("define",):
                self.constants[src] = short
            else:
                raise SystemExit("unexpected definition %s: %s" % (src, d["kind"]))
        # The format enumeration is whole: typeless and view formats included.
        self.need_enum("DXGI_FORMAT")

    def gvk_name(self, src):
        if src in self.short:
            return self.short[src]
        d = self.sdk[src]
        if d["kind"] == "enumerator":
            return strip_prefix(src)
        return pascal(strip_prefix(src))

    def need_type(self, name):
        if name in WINDOWS_TYPES or name not in self.sdk:
            return
        d = self.sdk[name]
        if d["kind"] == "struct":
            self.need_struct(name)
        elif d["kind"] == "enum":
            self.need_enum(name)
        elif d["kind"] == "typedef":
            self.typedefs.setdefault(name, self.gvk_name(name))
            self.need_type(d["of"])

    def need_enum(self, name):
        if name not in self.enums:
            self.enums[name] = self.gvk_name(name)

    def need_struct(self, name):
        if name in self.structs:
            return
        self.structs[name] = self.gvk_name(name)
        for word in re.findall(r"\b[A-Z_][A-Z0-9_]*\b", self.sdk[name]["body"]):
            if word != name and word in self.sdk and self.sdk[word]["kind"] in ("struct", "enum", "typedef"):
                self.need_type(word)

    def enumerators(self, enum):
        """The enumerators of an enumeration the code names (every one for the format enumeration)."""
        out = []
        for item, _ in self.sdk[enum]["items"]:
            if enum == "DXGI_FORMAT" or item in self.short:
                out.append(item)
        return out

    def header_of(self, src):
        if src == "DXGI_FORMAT":
            return "format"
        if src in SYSTEM:
            return "system"
        d = self.sdk.get(src, {})
        if d.get("kind") == "enum" and all(item in SYSTEM for item in self.enumerators(src)) and self.enumerators(src):
            return "system"
        return "vertex" if VERTEX.match(src) else "types"


# ------------------------------------------------------------------------------------------------------------------
# Probe and verification units (compiled against the Windows SDK, outside the repository)
# ------------------------------------------------------------------------------------------------------------------

SDK_INCLUDES = ["#define WIN32_LEAN_AND_MEAN", "#include <windows.h>", "#include <d3d11_4.h>", "#include <dxgi1_6.h>",
                "#include <d3d12.h>", "#include <d3d9.h>", "#include <d3dcompiler.h>", "#include <cstdio>",
                "#include <cstddef>", "#include <type_traits>"]


def probe(model, out):
    lines = SDK_INCLUDES + [
        "template <class T> void P(const char* n, T v) {",
        "  if constexpr (std::is_floating_point_v<T>) std::printf(\"%s float %.9g\\n\", n, (double)v);",
        "  else if constexpr (std::is_enum_v<T>) std::printf(\"%s enum %lld\\n\", n, (long long)v);",
        "  else if constexpr (std::is_same_v<T, long>) std::printf(\"%s long %ld\\n\", n, v);",
        "  else if constexpr (std::is_same_v<T, unsigned long>) std::printf(\"%s ulong %lu\\n\", n, v);",
        "  else if constexpr (std::is_unsigned_v<T>) std::printf(\"%s uint %llu\\n\", n, (unsigned long long)v);",
        "  else std::printf(\"%s int %lld\\n\", n, (long long)v);",
        "}", "int main() {"]
    for enum in sorted(model.enums):
        for item, _ in model.sdk[enum]["items"]:
            if item in model.enumerators(enum):
                lines.append("  P(\"%s\", %s);" % (item, item))
    for c in sorted(model.constants):
        lines.append("  P(\"%s\", %s);" % (c, c))
    lines += ["}", ""]
    open(out, "w").write("\n".join(lines))


def read_values(path):
    values = {}
    for line in open(path):
        name, kind, value = line.split()
        values[name] = (kind, value)
    return values


def fields(body):
    """Names of the fields of a structure body (members of anonymous unions included; bit fields left out)."""
    names = []
    for m in re.finditer(r"(\w+)\s*(\[[^\]]*\])?\s*(:\s*\d+\s*)?;", body):
        if not m.group(3):
            names.append(m.group(1))
    return names


def verify(model, out):
    lines = SDK_INCLUDES + ['#include "Layers/Vulkan/Core/gvk_vertex.h"', "#define SAME(a, b) static_assert((long long)(a) == "
                            "(long long)(b), #a)"]
    for enum in sorted(model.enums):
        if model.header_of(enum) == "system":
            continue
        for item in model.enumerators(enum):
            lines.append("SAME(gvk::%s, %s);" % (model.gvk_name(item), item))
    for c, short in sorted(model.constants.items()):
        if c in SYSTEM:
            continue
        lines.append("static_assert(gvk::%s == %s, \"%s\");" % (short, c, c))
    for s, short in sorted(model.structs.items()):
        if s in SYSTEM:
            continue
        lines.append("static_assert(sizeof(gvk::%s) == sizeof(%s) && alignof(gvk::%s) == alignof(%s), \"%s\");"
                     % (short, s, short, s, s))
        for f in fields(model.sdk[s]["body"]):
            lines.append("static_assert(offsetof(gvk::%s, %s) == offsetof(%s, %s), \"%s::%s\");" % (short, f, s, f, s, f))
    lines.append("int main() { return 0; }")
    open(out, "w").write("\n".join(lines) + "\n")


# ------------------------------------------------------------------------------------------------------------------
# Headers
# ------------------------------------------------------------------------------------------------------------------

def literal(text):
    """An SDK value written as a plain number is kept as written."""
    text = (text or "").strip()
    while text.startswith("(") and text.endswith(")"):
        text = text[1:-1].strip()
    return text if re.fullmatch(r"-?(?:0[xX][0-9A-Fa-f]+|\d+)[uUlL]*", text) else None


def translate(model, text):
    def sub(m):
        w = m.group(0)
        if w in model.structs or w in model.enums or w in model.typedefs:
            return "gvk::" + model.gvk_name(w)
        if w in model.sdk and model.sdk[w]["kind"] == "define" and w not in WINDOWS_TYPES:
            return model.values_of(w)
        # An SDK typedef the table does not name (a GPU address) is written as the type it stands for.
        if w in model.sdk and model.sdk[w]["kind"] == "typedef" and w not in WINDOWS_TYPES:
            return translate(model, model.sdk[w]["of"])
        return w
    text = re.sub(r"\b[A-Z_][A-Z0-9_]*\b", sub, text)
    return text


def emit_enum(model, enum, values):
    short = model.gvk_name(enum)
    out, seen = ["enum %s" % short, "{"], {}
    for item, written in model.sdk[enum]["items"]:
        if item not in model.enumerators(enum):
            continue
        name = model.gvk_name(item)
        # The SDK repeats enumerators under each version's prefix with the same value: one name is written.
        if name in seen:
            if values[item][1] != values[seen[name]][1]:
                raise SystemExit("%s: two values for %s" % (enum, name))
            continue
        seen[name] = item
        value = literal(written) or values[item][1]
        out.append("    %s = %s," % (name, value))
    out += ["};", ""]
    return out


def emit_struct(model, s):
    d = model.sdk[s]
    body = translate(model, d["body"])
    rows = []
    for line in body.split("\n"):
        line = " ".join(line.split())
        if not line:
            continue
        line = re.sub(r"\[ (\S+) \]", r"[\1]", line)
        rows.append(line)
    out, depth = ["%s %s" % (d["su"], model.gvk_name(s)), "{"], 1
    for line in rows:
        if line.startswith("}"):
            depth -= 1
        out.append("    " * depth + line)
        if line.endswith("{") or line == "{":
            depth += 1
    out += ["};", ""]
    # "union {" split over two lines in the SDK.
    text = "\n".join(out).replace("union\n", "union\n")
    return text.split("\n")


def order_structs(model, names):
    done, out = set(), []

    def visit(s):
        if s in done:
            return
        done.add(s)
        for word in re.findall(r"\b[A-Z_][A-Z0-9_]*\b", model.sdk[s]["body"]):
            if word in names and word != s:
                visit(word)
            elif word in model.typedefs and model.sdk[word]["of"] in names:
                visit(model.sdk[word]["of"])
        out.append(s)
    for s in sorted(names):
        visit(s)
    return out


def write(model, values):
    model.values_of = lambda name: values[name][1]
    groups = {"types": [], "vertex": [], "format": []}
    # Enumerations.
    for enum in sorted(model.enums, key=lambda e: model.gvk_name(e)):
        h = model.header_of(enum)
        if h != "system":
            groups[h] += emit_enum(model, enum, values)
    # Constants.
    consts = {"types": [], "vertex": []}
    for c, short in sorted(model.constants.items(), key=lambda kv: kv[1]):
        if c in SYSTEM:
            continue
        kind, value = values[c]
        written = model.sdk[c]["value"]
        if "_HRESULT_TYPEDEF_" in written or "MAKE_HRESULT" in written or c in ("D3D_OK",) or short.startswith(("ERR_", "STATUS_")):
            line = "inline constexpr HRESULT %s = static_cast<HRESULT>(0x%08X);" % (short, int(value) & 0xFFFFFFFF)
        elif kind == "float":
            line = "inline constexpr float %s = %sf;" % (short, value if "." in value or "e" in value else value + ".0")
        else:
            ctype = {"int": "int", "enum": "int", "uint": "unsigned", "long": "long", "ulong": "unsigned long"}[kind]
            line = "inline constexpr %s %s = %s;" % (ctype, short, literal(written) or value)
        consts[model.header_of(c) if model.header_of(c) == "vertex" else "types"].append(line)
    # Structures and type names.
    structs = [s for s in order_structs(model, set(model.structs)) if s not in SYSTEM]
    typedef_lines = {"types": [], "vertex": []}
    struct_typedefs = {}
    for t, short in sorted(model.typedefs.items(), key=lambda kv: kv[1]):
        of = model.sdk[t]["of"]
        h = "vertex" if VERTEX.match(t) else "types"
        if short == "u32" or t == "D3DCOLOR":
            continue
        if of in model.sdk and model.sdk[of]["kind"] == "struct":
            struct_typedefs.setdefault(of, []).append(short)
        elif of in model.sdk and model.gvk_name(of) == short:
            continue
        elif of in model.sdk:
            typedef_lines[h].append("using %s = %s;" % (short, model.gvk_name(of)))
        else:
            typedef_lines[h].append("using %s = %s;" % (short, of))
    struct_lines = {"types": [], "vertex": []}
    for s in structs:
        h = "vertex" if VERTEX.match(s) else "types"
        struct_lines[h] += emit_struct(model, s)
        for alias in struct_typedefs.get(s, []):
            struct_lines[h] += ["using %s = %s;" % (alias, model.gvk_name(s)), ""]
    for of, aliases in struct_typedefs.items():
        if of not in model.structs:
            raise SystemExit("typedef of a structure that is not defined: " + of)

    def file(name, about, includes, body):
        lines = HEADER + ["//", "// " + about, GENERATED, "#pragma once", ""] + includes + ["", "namespace gvk", "{"]
        lines += body
        while lines[-1] == "":
            lines.pop()
        lines += ["} // namespace gvk", ""]
        open(os.path.join(CORE, name), "wb").write("\n".join(lines).encode("latin-1"))
        return len(lines)

    sizes = {}
    sizes["gvk_format.h"] = file("gvk_format.h", "The formats of images and views (the values of the SDK's formats).",
                                 [], groups["format"])
    body = groups["types"] + consts["types"] + [""] + typedef_lines["types"] + [""] + struct_lines["types"] + [
        "// The subresource index of a mip level of an array slice.",
        "constexpr UINT CalcSubresource(UINT mip, UINT slice, UINT mipLevels) { return mip + slice * mipLevels; }"]
    sizes["gvk_types.h"] = file("gvk_types.h", "Enumerations, flags, structures and constants of the interface.",
                                ['#include "gvk_format.h"', "", "#include <windows.h>"], body)
    vbody = groups["vertex"] + consts["vertex"] + [""] + typedef_lines["vertex"] + [""] + struct_lines["vertex"] + VERTEX_TAIL
    sizes["gvk_vertex.h"] = file("gvk_vertex.h", "The vertex vocabulary of the engine's formats: declarations, FVF codes, "
                                 "packed colours.", ['#include "gvk_types.h"', "", "#include <vector>"], vbody)
    return sizes


VERTEX_TAIL = r"""// A packed colour as the engine's formats store it (A8R8G8B8).
constexpr DWORD COLOR_ARGB(unsigned a, unsigned r, unsigned g, unsigned b)
{
    return DWORD(((a & 0xff) << 24) | ((r & 0xff) << 16) | ((g & 0xff) << 8) | (b & 0xff));
}
constexpr DWORD COLOR_RGBA(unsigned r, unsigned g, unsigned b, unsigned a) { return COLOR_ARGB(a, r, g, b); }

// A format named by four characters, the first in the lowest byte.
constexpr DWORD FourCC(char a, char b, char c, char d)
{
    return DWORD(BYTE(a)) | (DWORD(BYTE(b)) << 8) | (DWORD(BYTE(c)) << 16) | (DWORD(BYTE(d)) << 24);
}

// The element that ends a declaration.
constexpr VertexElement DECL_END() { return {0xFF, 0, DECLTYPE_UNUSED, 0, 0, 0}; }

constexpr DWORD FVF_TEXCOORDSIZE2(DWORD) { return FVF_TEXTUREFORMAT2; }
constexpr DWORD FVF_TEXCOORDSIZE3(DWORD index) { return DWORD(FVF_TEXTUREFORMAT3 << (index * 2 + 16)); }
constexpr DWORD FVF_TEXCOORDSIZE4(DWORD index) { return DWORD(FVF_TEXTUREFORMAT4 << (index * 2 + 16)); }

// The helpers below are ported from FlexibleVertexFormat.h of DirectXMesh (Microsoft, MIT licence).
inline constexpr uint8_t DECL_TYPE_SIZES[] = {4, 8, 12, 16, 4, 4, 4, 8, 4, 4, 8, 4, 8, 4, 4, 4, 8};
static_assert(sizeof(DECL_TYPE_SIZES) == DECLTYPE_UNUSED);

// The bytes of one vertex of an FVF code; 0 for a code no vertex has.
constexpr size_t FvfVertexSize(const uint32_t fvfCode) noexcept
{
    if ((fvfCode & ((FVF_RESERVED0 | FVF_RESERVED2) & ~FVF_POSITION_MASK)) != 0)
        return 0;
    const size_t numCoords = (fvfCode & FVF_TEXCOUNT_MASK) >> FVF_TEXCOUNT_SHIFT;
    if (numCoords > 8)
        return 0;
    size_t vertexSize = 0;
    switch (fvfCode & FVF_POSITION_MASK)
    {
    case 0: break;
    case FVF_XYZ: vertexSize = 3 * sizeof(float); break;
    case FVF_XYZRHW:
    case FVF_XYZB1:
    case FVF_XYZW: vertexSize = 4 * sizeof(float); break;
    case FVF_XYZB2: vertexSize = 5 * sizeof(float); break;
    case FVF_XYZB3: vertexSize = 6 * sizeof(float); break;
    case FVF_XYZB4: vertexSize = 7 * sizeof(float); break;
    case FVF_XYZB5: vertexSize = 8 * sizeof(float); break;
    default: return 0;
    }
    if (fvfCode & FVF_NORMAL)
        vertexSize += 3 * sizeof(float);
    if (fvfCode & FVF_PSIZE)
        vertexSize += sizeof(uint32_t);
    if (fvfCode & FVF_DIFFUSE)
        vertexSize += sizeof(uint32_t);
    if (fvfCode & FVF_SPECULAR)
        vertexSize += sizeof(uint32_t);
    uint32_t textureFormats = fvfCode >> 16u;
    if (textureFormats)
    {
        for (size_t i = 0; i < numCoords; i++)
        {
            switch (textureFormats & 3)
            {
            case 0: vertexSize += 2 * sizeof(float); break;
            case 1: vertexSize += 3 * sizeof(float); break;
            case 2: vertexSize += 4 * sizeof(float); break;
            case 3: vertexSize += 1 * sizeof(float); break;
            }
            textureFormats >>= 2;
        }
    }
    else
        vertexSize += numCoords * (2 * sizeof(float));
    return vertexSize;
}

// The bytes of one vertex of a stream of a declaration (the largest end of its elements).
constexpr size_t DeclVertexSize(const VertexElement* pDecl, const uint32_t stream) noexcept
{
    if (!pDecl || stream >= 16u)
        return 0;
    size_t currentSize = 0;
    size_t count = 0;
    while (pDecl->Stream != 0xFF)
    {
        ++count;
        if (count > MAX_DECL_LENGTH)
            return 0;
        // Generated elements (texture coordinates of the UV method) take no bytes of the stream.
        if ((pDecl->Stream == stream) && (pDecl->Method != DECLMETHOD_UV))
        {
            if (pDecl->Type >= sizeof(DECL_TYPE_SIZES))
                return 0;
            const size_t slotSize = DECL_TYPE_SIZES[pDecl->Type];
            if (currentSize < slotSize + pDecl->Offset)
                currentSize = slotSize + pDecl->Offset;
        }
        ++pDecl;
    }
    return currentSize;
}

// The elements of a declaration before its end marker.
constexpr size_t DeclLength(const VertexElement* pDecl) noexcept
{
    if (!pDecl)
        return 0;
    size_t length = 0;
    while (pDecl->Stream != 0xFF)
    {
        if (length >= MAX_DECL_LENGTH)
            return 0;
        ++pDecl;
        ++length;
    }
    return length;
}

// The declaration of an FVF code, end marker included; false for a code no declaration says.
template <class Vector>
bool DeclFromFvf(uint32_t fvfCode, Vector& decl)
{
    static constexpr size_t s_texCoordSizes[] = {2 * sizeof(float), 3 * sizeof(float), 4 * sizeof(float), sizeof(float)};
    decl.clear();
    if ((fvfCode & ((FVF_RESERVED0 | FVF_RESERVED2) & ~FVF_POSITION_MASK)) != 0)
        return false;
    const uint32_t nTexCoords = (fvfCode & FVF_TEXCOUNT_MASK) >> FVF_TEXCOUNT_SHIFT;
    if (nTexCoords > 8)
        return false;
    size_t offset = 0;
    switch (fvfCode & FVF_POSITION_MASK)
    {
    case 0: break;
    case FVF_XYZRHW:
        decl.emplace_back(VertexElement{0, 0, DECLTYPE_FLOAT4, DECLMETHOD_DEFAULT, DECLUSAGE_POSITIONT, 0});
        offset = sizeof(float) * 4;
        break;
    case FVF_XYZW:
        decl.emplace_back(VertexElement{0, 0, DECLTYPE_FLOAT4, DECLMETHOD_DEFAULT, DECLUSAGE_POSITION, 0});
        offset = sizeof(float) * 4;
        break;
    default:
        decl.emplace_back(VertexElement{0, 0, DECLTYPE_FLOAT3, DECLMETHOD_DEFAULT, DECLUSAGE_POSITION, 0});
        offset = sizeof(float) * 3;
        break;
    }
    size_t weights = 0;
    switch (fvfCode & FVF_POSITION_MASK)
    {
    case FVF_XYZB1: weights = 1; break;
    case FVF_XYZB2: weights = 2; break;
    case FVF_XYZB3: weights = 3; break;
    case FVF_XYZB4: weights = 4; break;
    case FVF_XYZB5: weights = 5; break;
    }
    if (weights > 0)
    {
        if (fvfCode & (FVF_LASTBETA_UBYTE4 | FVF_LASTBETA_COLOR))
        {
            // One weight less: the last is where the indices are.
            if (weights > 1)
            {
                decl.emplace_back(VertexElement{0, static_cast<uint16_t>(offset), static_cast<uint8_t>(weights - 2),
                    DECLMETHOD_DEFAULT, DECLUSAGE_BLENDWEIGHT, 0});
                offset += sizeof(float) * (weights - 1);
            }
            decl.emplace_back(VertexElement{0, static_cast<uint16_t>(offset),
                static_cast<uint8_t>((fvfCode & FVF_LASTBETA_UBYTE4) ? DECLTYPE_UBYTE4 : DECLTYPE_COLOR),
                DECLMETHOD_DEFAULT, DECLUSAGE_BLENDINDICES, 0});
            offset += sizeof(uint32_t);
        }
        else if (weights == 5)
        {
            decl.clear();
            return false;
        }
        else
        {
            decl.emplace_back(VertexElement{0, static_cast<uint16_t>(offset), static_cast<uint8_t>(weights - 1),
                DECLMETHOD_DEFAULT, DECLUSAGE_BLENDWEIGHT, 0});
            offset += sizeof(float) * (weights - 1);
        }
    }
    if (fvfCode & FVF_NORMAL)
    {
        decl.emplace_back(VertexElement{0, static_cast<uint16_t>(offset), DECLTYPE_FLOAT3, DECLMETHOD_DEFAULT, DECLUSAGE_NORMAL, 0});
        offset += sizeof(float) * 3;
    }
    if (fvfCode & FVF_PSIZE)
    {
        decl.emplace_back(VertexElement{0, static_cast<uint16_t>(offset), DECLTYPE_FLOAT1, DECLMETHOD_DEFAULT, DECLUSAGE_PSIZE, 0});
        offset += sizeof(float);
    }
    if (fvfCode & FVF_DIFFUSE)
    {
        decl.emplace_back(VertexElement{0, static_cast<uint16_t>(offset), DECLTYPE_COLOR, DECLMETHOD_DEFAULT, DECLUSAGE_COLOR, 0});
        offset += sizeof(uint32_t);
    }
    if (fvfCode & FVF_SPECULAR)
    {
        decl.emplace_back(VertexElement{0, static_cast<uint16_t>(offset), DECLTYPE_COLOR, DECLMETHOD_DEFAULT, DECLUSAGE_COLOR, 1});
        offset += sizeof(uint32_t);
    }
    for (uint32_t t = 0; t < nTexCoords; ++t)
    {
        const size_t texCoordSize = s_texCoordSizes[(fvfCode >> (16 + t * 2)) & 0x3];
        // DECLTYPE_FLOAT1 is 0, DECLTYPE_FLOAT4 is 3.
        decl.emplace_back(VertexElement{0, static_cast<uint16_t>(offset), static_cast<uint8_t>(texCoordSize / sizeof(float) - 1),
            DECLMETHOD_DEFAULT, DECLUSAGE_TEXCOORD, static_cast<uint8_t>(t)});
        offset += texCoordSize;
    }
    decl.emplace_back(VertexElement{0xFF, 0, DECLTYPE_UNUSED, 0, 0, 0});
    return true;
}""".split("\n")

# The object interfaces (gvk.h): name, base, the SDK interfaces the methods come from, the methods the renderer
# calls (in the SDK's vtable order), and methods of the project's own written as they are.
INTERFACES = [
    ("DeviceChild", "Object", [], [], ["// The object's name in debugging tools (a copy is kept).",
                                       "virtual void SetDebugName(const char* name) = 0;"]),
    ("Resource", "DeviceChild", ["ID3D11Resource"], ["GetType"],
     ["// The texture this resource is, or null (no reference is added).",
      "virtual Texture2D* AsTexture2D() = 0;"]),
    ("Buffer", "Resource", ["ID3D11Buffer"], ["GetDesc"], []),
    ("Texture1D", "Resource", ["ID3D11Texture1D"], ["GetDesc"], []),
    ("Texture2D", "Resource", ["ID3D11Texture2D"], ["GetDesc"], []),
    ("Texture3D", "Resource", ["ID3D11Texture3D"], ["GetDesc"], []),
    ("View", "DeviceChild", ["ID3D11View"], ["GetResource"], []),
    ("ShaderResourceView", "View", ["ID3D11ShaderResourceView"], ["GetDesc"], []),
    ("RenderTargetView", "View", ["ID3D11RenderTargetView"], ["GetDesc"], []),
    ("DepthStencilView", "View", ["ID3D11DepthStencilView"], ["GetDesc"], []),
    ("UnorderedAccessView", "View", ["ID3D11UnorderedAccessView"], ["GetDesc"], []),
    ("BlendState", "DeviceChild", ["ID3D11BlendState"], ["GetDesc"], []),
    ("DepthStencilState", "DeviceChild", ["ID3D11DepthStencilState"], ["GetDesc"], []),
    ("RasterizerState", "DeviceChild", ["ID3D11RasterizerState"], ["GetDesc"], []),
    ("SamplerState", "DeviceChild", ["ID3D11SamplerState"], ["GetDesc"], []),
    ("InputLayout", "DeviceChild", [], [], []),
    ("VertexShader", "DeviceChild", [], [], []),
    ("HullShader", "DeviceChild", [], [], []),
    ("DomainShader", "DeviceChild", [], [], []),
    ("GeometryShader", "DeviceChild", [], [], []),
    ("PixelShader", "DeviceChild", [], [], []),
    ("ComputeShader", "DeviceChild", [], [], []),
    ("Program", "DeviceChild", [], [], []),
    ("Asynchronous", "DeviceChild", [], [], []),
    ("Query", "Asynchronous", ["ID3D11Query"], ["GetDesc"], []),
    ("CommandList", "DeviceChild", [], [], []),
    ("UserDefinedAnnotation", None, [], [],
     ["// The engine's scopes on the card, one inside another: labels for capture tools, the lines of -vkstats and the",
      "// passes the account of a hanging card names. A name lives as long as the program.",
      "virtual void BeginEvent(const char* name) = 0;", "virtual void EndEvent() = 0;"]),
    ("Context", "DeviceChild", ["ID3D11DeviceContext", "ID3D11DeviceContext1"],
     ["DrawIndexed", "Draw", "Map", "Unmap",
      "IASetInputLayout", "IASetVertexBuffers", "IASetIndexBuffer", "DrawIndexedInstanced",
      "IASetPrimitiveTopology", "Begin", "End", "GetData", "OMSetBlendState", "OMSetDepthStencilState", "Dispatch",
      "DispatchIndirect", "RSSetState", "RSSetViewports", "RSSetScissorRects", "CopySubresourceRegion", "CopyResource",
      "UpdateSubresource", "ClearUnorderedAccessViewUint", "ClearUnorderedAccessViewFloat", "ResolveSubresource",
      "ExecuteCommandList", "CSSetUnorderedAccessViews", "ClearState",
      "Flush", "GetType", "FinishCommandList"],
     ["// The frame whose memory the work recorded from here on uses. It moves at a present; in a long run without one, in this",
      "// call and in the ones that upload data (WriteConstants does not move it).",
      "virtual UINT64 Frame() = 0;",
      "// Copies `bytes` of data into the frame's memory. False when there is none.",
      "virtual bool WriteConstants(const void* data, UINT bytes, gvk::Constants& constants) = 0;",
      "virtual void SetConstants(const gvk::ConstantBinding* bindings, UINT count) = 0;",
      "// A view stays in its slot until another takes it. A draw or a dispatch that writes the resource itself reads it as null.",
      "virtual void SetShaderResources(gvk::Stage stage, UINT start, UINT num, gvk::ShaderResourceView* const* views) = 0;",
      "virtual void SetSamplers(gvk::Stage stage, UINT start, UINT num, gvk::SamplerState* const* samplers) = 0;",
      "// The shaders of the draws that follow; null takes them away.",
      "virtual void SetProgram(gvk::Program* program) = 0;",
      "virtual void CSSetShader(gvk::ComputeShader* pComputeShader) = 0;",
      "// Ends the open pass and makes `desc` the attachments of the draws that follow.",
      "virtual void BeginPass(const gvk::PassDesc& desc) = 0;",
      "// Ends the open pass: its clears are carried out and its attachments unbound, so they can be read.",
      "virtual void EndPass() = 0;",
      "// Clears a view at once; a view that is an attachment of the open pass is cleared in its pass.",
      "virtual void ClearView(gvk::RenderTargetView* pRenderTargetView, const FLOAT ColorRGBA[4]) = 0;",
      "virtual void ClearView(gvk::DepthStencilView* pDepthStencilView, UINT ClearFlags, FLOAT Depth, UINT8 Stencil) = 0;",
      "// The context's debug events (no reference is added; null when the context has none).",
      "virtual UserDefinedAnnotation* Annotation() = 0;"]),
    ("Device", "Object", ["ID3D11Device"],
     ["CreateBuffer", "CreateTexture1D", "CreateTexture2D", "CreateTexture3D", "CreateShaderResourceView",
      "CreateUnorderedAccessView", "CreateRenderTargetView", "CreateDepthStencilView", "CreateInputLayout",
      "CreateVertexShader", "CreateGeometryShader", "CreatePixelShader", "CreateHullShader", "CreateDomainShader",
      "CreateComputeShader", "CreateBlendState", "CreateDepthStencilState", "CreateRasterizerState",
      "CreateSamplerState", "CreateQuery", "CreateDeferredContext", "CheckFormatSupport", "CheckFeatureSupport",
      "GetDeviceRemovedReason"],
     ["// The program holds its shaders. Refused without a vertex shader.",
      "virtual HRESULT CreateProgram(const gvk::ProgramDesc& desc, gvk::Program** program) = 0;"]),
    ("SwapChain", "Object", ["IDXGISwapChain", "IDXGISwapChain1"],
     ["Present", "GetDesc", "ResizeBuffers", "ResizeTarget",
      "GetDesc1"],
     ["// A buffer of the chain (0: the current back buffer), with a reference added.",
      "virtual HRESULT GetBuffer(UINT Buffer, gvk::Texture2D** ppSurface) = 0;"]),
]
# Interfaces the renderer names in signatures without calling a method of theirs.
OPAQUE = ["ClassLinkage", "Output"]
SDK_INTERFACE_NAMES = {"ID3D11ClassLinkage": "ClassLinkage", "IDXGIOutput": "Output", "IDXGISurface": "Texture2D"}


def interface_name(sdk_name):
    if sdk_name in SDK_INTERFACE_NAMES:
        return SDK_INTERFACE_NAMES[sdk_name]
    for gvk_name, _, sources, _, _ in INTERFACES:
        if sdk_name in sources:
            return gvk_name
    for p in ("ID3D11", "ID3D10", "ID3D12", "IDXGI", "ID3D"):
        if sdk_name.startswith(p):
            base = re.sub(r"(Device|DeviceContext|SwapChain|Factory|Adapter|Output)\d$", r"\1", sdk_name[len(p):])
            return {"DeviceContext": "Context", "Asynchronous": "Asynchronous"}.get(base, base)
    return None


def write_interfaces(model):
    def sig(params):
        out = []
        for p in [x.strip() for x in params.split(",") if x.strip()]:
            def sub(m):
                w = m.group(0)
                if re.match(r"I(?:D3D|DXGI)\w+$", w):
                    return "gvk::" + interface_name(w)
                if w in model.structs or w in model.enums or w in model.typedefs:
                    return "gvk::" + model.gvk_name(w)
                return w
            p = re.sub(r"\b\w+\b", sub, p)
            p = re.sub(r"\s*\*\s*", "* ", p).replace("* *", "**").replace("* const*", "* const*")
            p = re.sub(r"\s+", " ", p).replace(" *", "*").replace("[ ", "[").replace(" ]", "]").strip()
            out.append(p)
        return ", ".join(out)

    def ret(r):
        return "gvk::" + model.gvk_name(r) if (r in model.enums or r in model.structs) else r

    lines = HEADER + ["//", "// The object interfaces of the core: each with the methods the renderer calls.",
                      "// Written by tools/vulkan_native/gen_gvk.py; signatures and orders are the Windows SDK's.",
                      "#pragma once", "", '#include "gvk_constants.h"', '#include "gvk_vertex.h"', "",
                      "namespace gvk", "{"]
    lines += ["class %s;" % name for name, *_ in INTERFACES] + ["class %s;" % n for n in OPAQUE] + [""]
    lines += ["// The root of the core's objects: a count of references kept in the object; the last Release destroys it.",
              "class Object", "{", "public:", "    virtual ULONG AddRef() = 0;", "    virtual ULONG Release() = 0;", "",
              "protected:", "    ~Object() = default;", "};", ""]
    count = 0
    for name, base, sources, methods, extra in INTERFACES:
        table = {}
        for s in sources:
            for r, m, p in model.sdk[s]["methods"]:
                table.setdefault(m, (r, p))
        order = []
        for s in sources:
            order += [m for _, m, _ in model.sdk[s]["methods"] if m in methods and m not in order]
        missing = [m for m in methods if m not in order]
        if missing:
            raise SystemExit("%s: no such methods %s" % (name, missing))
        lines += ["class %s%s" % (name, " : public " + base if base else ""), "{", "public:"]
        for m in order:
            r, p = table[m]
            lines.append("    virtual %s %s(%s) = 0;" % (ret(r), m, sig(p)))
            count += 1
        for e in extra:
            lines.append("    " + e)
            count += e.startswith("virtual")
        lines += ["", "protected:", "    ~%s() = default;" % name, "};", ""]
    lines += ["} // namespace gvk", ""]
    open(os.path.join(CORE, "gvk.h"), "wb").write("\n".join(lines).encode("latin-1"))
    return len(lines), len(INTERFACES) + 1, count + 2


# SDK names the headers define beyond the table: what the vertex helpers above use.
EXTRA = ["D3DFVF_RESERVED0", "D3DFVF_RESERVED2", "D3DFVF_POSITION_MASK", "D3DFVF_TEXCOUNT_MASK", "D3DFVF_TEXCOUNT_SHIFT",
         "D3DFVF_XYZ", "D3DFVF_XYZRHW", "D3DFVF_XYZB1", "D3DFVF_XYZB2", "D3DFVF_XYZB3", "D3DFVF_XYZB4", "D3DFVF_XYZB5",
         "D3DFVF_XYZW", "D3DFVF_NORMAL", "D3DFVF_PSIZE", "D3DFVF_DIFFUSE", "D3DFVF_SPECULAR", "D3DFVF_LASTBETA_UBYTE4",
         "D3DFVF_LASTBETA_D3DCOLOR", "D3DFVF_TEXTUREFORMAT2", "D3DFVF_TEXTUREFORMAT3", "D3DFVF_TEXTUREFORMAT4",
         "D3DDECLTYPE_FLOAT1", "D3DDECLTYPE_FLOAT3", "D3DDECLTYPE_FLOAT4", "D3DDECLTYPE_UBYTE4", "D3DDECLTYPE_D3DCOLOR",
         "D3DDECLTYPE_UNUSED", "D3DDECLMETHOD_DEFAULT", "D3DDECLMETHOD_UV", "D3DDECLUSAGE_POSITION",
         "D3DDECLUSAGE_POSITIONT", "D3DDECLUSAGE_BLENDWEIGHT", "D3DDECLUSAGE_BLENDINDICES", "D3DDECLUSAGE_NORMAL",
         "D3DDECLUSAGE_PSIZE", "D3DDECLUSAGE_COLOR", "D3DDECLUSAGE_TEXCOORD", "MAXD3DDECLLENGTH"]


def main():
    if len(sys.argv) != 4 or sys.argv[1] not in ("probe", "write", "verify"):
        print(__doc__)
        sys.exit(2)
    model = Model(sys.argv[2])
    if sys.argv[1] == "probe":
        probe(model, sys.argv[3])
    elif sys.argv[1] == "verify":
        verify(model, sys.argv[3])
    else:
        sizes = write(model, read_values(sys.argv[3]))
        lines, interfaces, methods = write_interfaces(model)
        sizes["gvk.h"] = lines
        for name, n in sorted(sizes.items()):
            print("%s %d lines" % (name, n))
        print("gvk.h: %d interfaces, %d methods" % (interfaces, methods))


if __name__ == "__main__":
    main()
