"""Check that every stage combination the Vulkan renderer builds still links, without the game.

The Vulkan renderer (xrRender_R6.dll, src/Layers/Vulkan) compiles the engine's HLSL to SPIR-V with DXC and
links the stages of a pipeline by semantic (vk_spirv.cpp, RelinkInputs): an input takes the location of the
earlier stage's output with the same semantic, index and patch flag. Nothing is refused; what does not match
is read undefined. The ways it happens:

    unwritten  the later stage reads a semantic the earlier one never writes
    wider      the later stage reads more components or locations than the earlier one writes
    type       both have it with different component types (a warning: the bits are reinterpreted)

It assembles the shader tree the game reads (the unpacked archive's r3 folder, the loose overlay of
packaging/dead-air-x64/compatibility/gamedata/shaders/r3 on top) and collects every stage combination the
module's sources can ask for: string literals in the C++ its sources.cmake compiles (r_Pass, r_TessPass,
PassSET_Shaders), the Lua shader scripts (:begin), the names uber_deffer / uber_shadow put together at run
time (mirrored, tessellation included), the few variables pinned down in DYNAMIC_PASSES and the passes built
in code (EXTRA_PIPELINES). A name with no file is linked with stub_default in its place, as CreateShader
does. Each stage is compiled the way da_dxc_compile_engine compiles it: DXC (Externals/dxc) with its own
preprocessor and the engine's includer, the shader library's SPIR-V arguments (gvk_shader_compile.cpp), the
GRIZZLY_* macros, in every permutation of the preset ladder (plus the console-only MSAA alpha-test modes),
bare and with the defines the game adds ("+game"), a model vertex shader in every skinning mode. The stage
interfaces are read straight out of the SPIR-V.

    python tools\\qa\\Check-ShaderLinkage.py                   # everything
    python tools\\qa\\Check-ShaderLinkage.py --filter sunshafts
    python tools\\qa\\Check-ShaderLinkage.py --list            # just the pipelines and where they come from
    python tools\\qa\\Check-ShaderLinkage.py --dump da_taa.ps  # one shader's interface, per permutation
    python tools\\qa\\Check-ShaderLinkage.py --verbose         # also the combinations with a missing file
    python tools\\qa\\Check-ShaderLinkage.py --plain           # the -dxc_plain session (no wave ops, no min16)

A stage name may carry engine options, "name(OPT_A,OPT_B,)": they become defines, as when the blender adds
them with addShaderOption. Mesh pipelines (a "#ms" vertex slot, an optional "#as" geometry slot) link the
mesh shader to the pixel shader over its vertex and primitive outputs. tools/qa/Check-DxcShaders.py compiles
every shader of the tree with the same code and compares two trees' SPIR-V.

Exit code 1 when a pipeline does not link. Type warnings, pipelines built only behind a legacy switch
(GATES) and shaders that fail to compile are reported without failing the run.
"""
import argparse
import concurrent.futures
import ctypes
import fnmatch
import hashlib
import itertools
import os
import pathlib
import re
import struct
import sys
import threading
from ctypes import POINTER, byref, c_long, c_size_t, c_uint, c_ulong, c_void_p, c_wchar_p

REPO = pathlib.Path(__file__).resolve().parents[2]
DEFAULT_UNPACK = pathlib.Path(r"D:\Games\Dead Air\_work\da_unpack")
DEFAULT_LOOSE = REPO / "packaging" / "dead-air-x64" / "compatibility" / "gamedata" / "shaders" / "r3"
ARCHIVE_LAYERS = ("configs", "xtra", "ours")
VULKAN_SOURCES = REPO / "src" / "Layers" / "Vulkan"

# r4_shaders.cpp sets these for every shader whatever the quality tier (SMAP_ARRAY: the sun cascades are one
# texture array); the permutations are the ones the preset ladder produces.
ALWAYS = (("SM_5", "1"), ("SMAP_size", "2048"), ("USE_HWSMAP", "1"), ("SMAP_ARRAY", "1"))
PERMS = (
    ("Extreme", ("USE_SOFT_WATER=1", "USE_REFLECTIONS=1", "SSR_QUALITY=4", "SSR_JITTER=1", "GBUFFER_OPTIMIZATION=1", "MSAA_SAMPLES=1")),
    ("High", ("USE_SOFT_WATER=1", "USE_REFLECTIONS=1", "SSR_QUALITY=3", "GBUFFER_OPTIMIZATION=1", "MSAA_SAMPLES=1")),
    ("Default", ("USE_SOFT_WATER=1", "USE_REFLECTIONS=1", "SSR_QUALITY=2", "GBUFFER_OPTIMIZATION=1", "MSAA_SAMPLES=1")),
    ("Low", ("USE_REFLECTIONS=1", "SSR_QUALITY=1", "GBUFFER_OPTIMIZATION=1", "MSAA_SAMPLES=1")),
    ("Minimum", ("MSAA_SAMPLES=1",)),
    ("NoGbufOpt", ("USE_SOFT_WATER=1", "USE_REFLECTIONS=1", "SSR_QUALITY=3", "MSAA_SAMPLES=1")),
    ("MSAA4", ("USE_SOFT_WATER=1", "USE_REFLECTIONS=1", "SSR_QUALITY=3", "GBUFFER_OPTIMIZATION=1", "USE_MSAA=1", "MSAA_SAMPLES=4")),
    # The console-only MSAA alpha-test modes (r3_msaa_alphatest, r3_msaa_opt; r2.cpp picks one of three),
    # which move SV_Position and SV_Coverage around in the pixel inputs.
    ("MSAA4-atoc", ("USE_SOFT_WATER=1", "USE_REFLECTIONS=1", "SSR_QUALITY=3", "GBUFFER_OPTIMIZATION=1", "USE_MSAA=1", "MSAA_SAMPLES=4",
                    "MSAA_ALPHATEST_DX10_0_ATOC=1")),
    ("MSAA4-opt-atoc", ("USE_SOFT_WATER=1", "USE_REFLECTIONS=1", "SSR_QUALITY=3", "GBUFFER_OPTIMIZATION=1", "USE_MSAA=1", "MSAA_SAMPLES=4",
                        "MSAA_OPTIMIZATION=1", "MSAA_ALPHATEST_DX10_1_ATOC=1")),
    ("MSAA4-opt-native", ("USE_SOFT_WATER=1", "USE_REFLECTIONS=1", "SSR_QUALITY=3", "GBUFFER_OPTIMIZATION=1", "USE_MSAA=1", "MSAA_SAMPLES=4",
                          "MSAA_OPTIMIZATION=1", "MSAA_ALPHATEST_DX10_1=1")),
)
SKINS = ("SKIN_NONE", "SKIN_0", "SKIN_1", "SKIN_2", "SKIN_3", "SKIN_4")

# The rest of what r4_shaders.cpp defines in the game: the constants (advanced post-process on, hardware
# shadow maps with PCF) and what each preset of the ladder switches on (rspec_*.ltx plus the *_by_preset tables
# in xrRender_console.cpp). Some of these change interfaces - USE_SOFT_PARTICLES adds an input to the particle
# pixel shaders - so every permutation is also checked with them, labelled "+game".
GAME_COMMON = ("FP16_FILTER=1", "FP16_BLEND=1", "USE_HWSMAP_PCF=1", "USE_BRANCHING=1", "USE_VTF=1",
               "USE_LENS_DIRT=1", "USE_DOF=1")
GAME_HIGH = ("USE_SOFT_PARTICLES=1", "ALLOW_STEEPPARALLAX=1", "SSAO_QUALITY=2", "USE_GTAO=1",
             "SUN_SHAFTS_QUALITY=2", "SUN_QUALITY=3", "USE_SSHAFTS=1", "USE_LENS_WATER=1")
GAME = {
    "Extreme": ("USE_SOFT_PARTICLES=1", "ALLOW_STEEPPARALLAX=1", "SSAO_QUALITY=3", "USE_GTAO=1",
                "SUN_SHAFTS_QUALITY=3", "SUN_QUALITY=4", "USE_SSHAFTS=1", "USE_LENS_WATER=1"),
    "High": GAME_HIGH,
    "Default": ("USE_SOFT_PARTICLES=1", "ALLOW_STEEPPARALLAX=1", "SSAO_QUALITY=1", "SUN_SHAFTS_QUALITY=1",
                "SUN_QUALITY=2", "USE_SSHAFTS=1", "USE_LENS_WATER=1"),
    "Low": ("SUN_QUALITY=1",),
    "Minimum": (),
    "NoGbufOpt": GAME_HIGH,
    # No GTAO under MSAA (r4_shaders.cpp).
    "MSAA4": tuple(d for d in GAME_HIGH if d != "USE_GTAO=1"),
}
for _perm in ("MSAA4-atoc", "MSAA4-opt-atoc", "MSAA4-opt-native"):
    GAME[_perm] = GAME["MSAA4"]

# Compile failures that are not linkage problems (permutation names match as shell patterns).
KNOWN_UNBUILDABLE = {("gather.ps", "*"), ("gtao_render.ps", "MSAA4*")}

# Pipeline order. "as"/"ms" are the amplification and mesh stages.
STAGES = ("as", "ms", "vs", "hs", "ds", "gs", "ps")
MESH_STAGES = ("as", "ms")


# ---------------------------------------------------------------------------------------------
# Shader tree


class Tree:
    """The r3 folder as the game sees it: archive layers in order, the loose overlay last."""

    def __init__(self, unpack, loose):
        self.files = {}
        for layer in ARCHIVE_LAYERS:
            self._add(unpack / layer / "shaders" / "r3", layer)
        # A flat extraction of the archives' merged folder serves as well as the layers.
        self._add(unpack / "r3", "flat")
        self._add(loose, "loose")
        self._texts = {}
        self._lock = threading.Lock()

    def _add(self, root, tag):
        if not root.is_dir():
            return
        for path in root.rglob("*"):
            if path.is_file():
                self.files[path.relative_to(root).as_posix().lower()] = (path, tag)

    def lookup(self, name):
        return self.files.get(name.replace("\\", "/").lower())

    def names(self, suffix):
        return sorted(k for k in self.files if k.endswith(suffix))

    def text(self, name):
        """A file's bytes as the engine hands them to DXC (make_utf8), read once."""
        key = name.replace("\\", "/").lower()
        with self._lock:
            if key in self._texts:
                return self._texts[key]
        hit = self.files.get(key)
        data = make_utf8(hit[0].read_bytes()) if hit else None
        with self._lock:
            self._texts[key] = data
        return data


def make_utf8(data):
    """gvk_shader_compile.cpp MakeUtf8: UTF-8 as it is; any other text (cp1251 comments) with every byte past
    ASCII replaced, so the text never depends on the machine's code page."""
    try:
        data.decode("utf-8")
        return data
    except UnicodeDecodeError:
        return bytes(b if b < 0x80 else 0x3F for b in data)


def normalize(path):
    """da_dxc_normalize: forward slashes, "." dropped, ".." folded."""
    parts = []
    for part in path.replace("\\", "/").split("/"):
        if part == "..":
            if parts:
                parts.pop()
        elif part and part != ".":
            parts.append(part)
    return "/".join(parts)


# ---------------------------------------------------------------------------------------------
# DXC in process (Externals/dxc), driven as the shader library drives it


DEFAULT_DXC_DIR = REPO / "Externals" / "dxc" / "bin" / "x64"

# gvk_shader_compile.cpp kArguments, in order. The last one is dropped on the retry of a module that needs a
# texel pointer to an image of a known format.
LIBRARY_ARGS = ("-spirv", "-fspv-target-env=vulkan1.3", "-fvk-use-dx-layout", "-fvk-support-nonzero-base-vertex",
                "-fvk-support-nonzero-base-instance", "-fvk-use-dx-position-w", "-fspv-preserve-bindings",
                "-fvk-b-shift", "1000", "0", "-fvk-t-shift", "2000", "0", "-fvk-s-shift", "3000", "0",
                "-fvk-u-shift", "4000", "0", "-Zpr", "-D", "GRIZZLY_SPIRV=1", "-Wno-vk-ignored-features",
                "-Wno-vk-emulated-features", "-fspv-use-unknown-image-format")
# da_dxc.cpp k_engine_args and k_native_args.
ENGINE_ARGS = ("-Wno-conversion", "-Wno-for-redefinition", "-Wno-effects-syntax", "-Wno-unknown-pragmas",
               "-I", ".")
NATIVE_ARGS = ("-Wno-unknown-pragmas", "-I", ".")
# A release build's flags (CompileOptimizeMore).
OPTIMIZE = ("-O3",)
ENGINE_MODEL_CAP = 0x66
MESH_MIN_MODEL = 0x65


def engine_macros(model, wave_lanes, min16):
    """The macros da_dxc_compile_engine appends to the engine's own (wave and min16 are off with -dxc_plain)."""
    macros = [("GRIZZLY_DXC", "1"), ("GRIZZLY_VULKAN", "1"), ("GRIZZLY_SM", f"{model:X}")]
    if wave_lanes:
        macros.append(("GRIZZLY_WAVE_LANES", str(wave_lanes)))
    if min16:
        macros.append(("GRIZZLY_MIN16", "1"))
    return tuple(macros)


def engine_target(stage, model):
    return f"{stage}_6_{model & 0xF}"


class GUID(ctypes.Structure):
    _fields_ = [("Data1", c_uint), ("Data2", ctypes.c_ushort), ("Data3", ctypes.c_ushort), ("Data4", ctypes.c_ubyte * 8)]

    @staticmethod
    def of(text):
        import uuid
        u = uuid.UUID(text)
        g = GUID()
        g.Data1, g.Data2, g.Data3 = u.fields[0], u.fields[1], u.fields[2]
        for i, b in enumerate(u.bytes[8:]):
            g.Data4[i] = b
        return g


CLSID_DxcCompiler = GUID.of("73e22d93-e6ce-47f3-b5bf-f0664f39c1b0")
CLSID_DxcUtils = GUID.of("6245d6af-66e0-48fd-80b4-4d271796748c")
IID_IDxcCompiler3 = GUID.of("228B4687-5A6A-4730-900C-9702B2203F54")
IID_IDxcUtils = GUID.of("4605C4CB-2019-492A-ADA4-65F20BB7D67F")
IID_IDxcResult = GUID.of("58346CDA-DDE7-4497-9461-6F87AF5E0659")
IID_IDxcBlob = GUID.of("8BA5FB08-5195-40e2-AC58-0D989C3A0102")
IID_IDxcBlobUtf8 = GUID.of("3DA636C9-BA71-4024-A301-30CBF125305B")
DXC_OUT_OBJECT, DXC_OUT_ERRORS = 1, 2
DXC_CP_UTF8 = 65001
E_FAIL = -2147467259


def vcall(obj, index, restype, argtypes, *args):
    """Call a COM method by vtable index."""
    vtbl = ctypes.cast(obj, POINTER(POINTER(c_void_p)))[0]
    fn = ctypes.WINFUNCTYPE(restype, c_void_p, *argtypes)(vtbl[index])
    return fn(obj, *args)


def com_release(obj):
    if obj:
        vcall(obj, 2, c_ulong, [])


def blob_data(blob):
    ptr = vcall(blob, 3, c_void_p, [])
    size = vcall(blob, 4, c_size_t, [])
    return ctypes.string_at(ptr, size) if size else b""


class DxcBuffer(ctypes.Structure):
    _fields_ = [("Ptr", c_void_p), ("Size", c_size_t), ("Encoding", c_uint)]


QI_FN = ctypes.WINFUNCTYPE(c_long, c_void_p, POINTER(GUID), POINTER(c_void_p))
REF_FN = ctypes.WINFUNCTYPE(c_ulong, c_void_p)
LOAD_FN = ctypes.WINFUNCTYPE(c_long, c_void_p, c_wchar_p, POINTER(c_void_p))


class IncludeVtbl(ctypes.Structure):
    _fields_ = [("QueryInterface", QI_FN), ("AddRef", REF_FN), ("Release", REF_FN), ("LoadSource", LOAD_FN)]


class IncludeObj(ctypes.Structure):
    _fields_ = [("lpVtbl", POINTER(IncludeVtbl))]


class IncludeHandler:
    """The engine's includers. DXC offers the name relative to the including file first, then from the root
    ("-I ."); da_dxc_engine_include opens it under r3, else under the shader root itself, and
    da_dxc_native_include under r3 only."""

    def __init__(self, tree, utils, native):
        self.tree, self.utils, self.native = tree, utils, native
        self._qi = QI_FN(lambda this, riid, ppv: self._query(this, ppv))
        self._ref = REF_FN(lambda _this: 1)
        self._load = LOAD_FN(self._on_load)
        self._vtbl = IncludeVtbl(self._qi, self._ref, self._ref, self._load)
        self.obj = IncludeObj(ctypes.pointer(self._vtbl))

    @staticmethod
    def _query(this, ppv):
        ppv[0] = this
        return 0

    def resolve(self, name):
        path = normalize(name)
        if not path:
            return None
        if self.tree.lookup(path):
            return path
        if not self.native and path.lower().startswith("r3/") and self.tree.lookup(path[3:]):
            return path[3:]
        return None

    def _on_load(self, _this, filename, pp_blob):
        try:
            path = self.resolve(filename)
            if not path:
                pp_blob[0] = None
                return E_FAIL
            data = self.tree.text(path)
            blob = c_void_p()
            hr = vcall(self.utils, 6, c_long, [c_void_p, c_uint, c_uint, POINTER(c_void_p)], data, len(data),
                       DXC_CP_UTF8, byref(blob))
            pp_blob[0] = blob.value
            return hr
        except Exception:  # noqa: BLE001 - never raise into the compiler
            return E_FAIL


class Dxc:
    """dxcompiler.dll with one IDxcCompiler3 / IDxcUtils and the includers per thread, as the shader library
    keeps them."""

    def __init__(self, tree, dxc_dir=DEFAULT_DXC_DIR):
        self.dir = pathlib.Path(dxc_dir)
        self.dll = ctypes.WinDLL(str(self.dir / "dxcompiler.dll"))
        self.create = self.dll.DxcCreateInstance
        self.create.restype = c_long
        self.create.argtypes = [POINTER(GUID), POINTER(GUID), POINTER(c_void_p)]
        self.tree = tree
        self.local = threading.local()

    def _thread(self):
        local = self.local
        if not hasattr(local, "compiler"):
            u, c = c_void_p(), c_void_p()
            self.create(byref(CLSID_DxcUtils), byref(IID_IDxcUtils), byref(u))
            self.create(byref(CLSID_DxcCompiler), byref(IID_IDxcCompiler3), byref(c))
            local.utils, local.compiler = u.value, c.value
            local.engine = IncludeHandler(self.tree, u.value, False)
            local.native = IncludeHandler(self.tree, u.value, True)
        return local

    def compile(self, source, name, entry, target, hlsl, defines, extra_args, native=False, optimize=True):
        """Source bytes -> (SPIR-V words as bytes or None, messages), with gvk_shader_compile.cpp's argument order
        and its retry without -fspv-use-unknown-image-format."""
        local = self._thread()
        handler = local.native if native else local.engine
        args = list(LIBRARY_ARGS)
        for attempt in range(2):
            argv_list = [name, "-E", entry, "-T", target, "-HV", str(hlsl)]
            for k, v in defines:
                argv_list += ["-D", f"{k}={v}"]
            argv_list += args + (list(OPTIMIZE) if optimize else []) + list(extra_args)
            spirv, messages = self._run(local, source, argv_list, handler)
            if spirv is not None or attempt or "OpImageTexelPointer" not in messages:
                return spirv, messages
            args = args[:-1]
        return None, messages

    @staticmethod
    def _run(local, source, argv_list, handler):
        argv = (c_wchar_p * len(argv_list))(*argv_list)
        buf = DxcBuffer(ctypes.cast(ctypes.c_char_p(source), c_void_p), len(source), DXC_CP_UTF8)
        result = c_void_p()
        hr = vcall(local.compiler, 3, c_long,
                   [POINTER(DxcBuffer), POINTER(c_wchar_p), c_uint, c_void_p, POINTER(GUID), POINTER(c_void_p)],
                   byref(buf), argv, len(argv_list), ctypes.addressof(handler.obj), byref(IID_IDxcResult),
                   byref(result))
        if hr < 0 or not result.value:
            return None, f"DXC failed (0x{hr & 0xffffffff:08X})"
        res = result.value
        status = c_long()
        vcall(res, 3, c_long, [POINTER(c_long)], byref(status))
        get = [c_uint, POINTER(GUID), POINTER(c_void_p), POINTER(c_void_p)]
        errors = c_void_p()
        vcall(res, 7, c_long, get, DXC_OUT_ERRORS, byref(IID_IDxcBlobUtf8), byref(errors), None)
        msg = ""
        if errors.value:
            msg = blob_data(errors.value).rstrip(b"\0").decode("utf-8", "replace")
            com_release(errors.value)
        spirv = None
        if status.value >= 0:
            o = c_void_p()
            vcall(res, 7, c_long, get, DXC_OUT_OBJECT, byref(IID_IDxcBlob), byref(o), None)
            if o.value:
                data = blob_data(o.value)
                com_release(o.value)
                if len(data) >= 20 and len(data) % 4 == 0:
                    spirv = data
        com_release(res)
        return spirv, msg


def first_error(msg):
    for line in msg.splitlines():
        if "error:" in line:
            return line.strip()
    return (msg.strip().splitlines() or ["compilation failed"])[0]


# ---------------------------------------------------------------------------------------------
# The stage interface of a SPIR-V module, read as gvk_spirv_reflect.cpp reads it


EXECUTION_MODELS = {0: "vs", 1: "hs", 2: "ds", 3: "gs", 4: "ps", 5: "cs", 5267: "as", 5268: "ms", 5364: "as", 5365: "ms"}
DEC_BUILTIN, DEC_LOCATION, DEC_PATCH, DEC_PER_PRIMITIVE = 11, 30, 15, 5271
SC_INPUT, SC_OUTPUT = 1, 3


class Var:
    __slots__ = ("semantic", "index", "location", "locations", "components", "kind", "patch", "builtin", "primitive")

    def label(self):
        return f"{self.semantic}{self.index}" if self.builtin is None else f"builtin {self.builtin}"

    def describe(self):
        place = f"loc {self.location}" + (f"+{self.locations - 1}" if self.locations > 1 else "")
        flags = " patch" if self.patch else ""
        flags += " primitive" if self.primitive else ""
        return f"{self.label():<22} {place:<8} {self.kind}{self.components}{flags}"


class Interface:
    __slots__ = ("stage", "inputs", "outputs")


def spirv_interface(blob):
    words = struct.unpack(f"<{len(blob) // 4}I", blob)
    if words[0] != 0x07230203:
        raise ValueError("not a SPIR-V module")
    names, decos, types, consts, variables = {}, {}, {}, {}, {}
    model, interface = None, ()
    i = 5
    while i < len(words):
        count, op = words[i] >> 16, words[i] & 0xFFFF
        if not count:
            break
        ins = words[i:i + count]
        if op == 15 and model is None:
            model = ins[1]
            j = 3
            while j < count and all((ins[j] >> s) & 0xFF for s in (0, 8, 16, 24)):
                j += 1
            interface = ins[j + 1:]
        elif op == 5:
            raw = struct.pack(f"<{count - 2}I", *ins[2:])
            names[ins[1]] = raw.split(b"\0", 1)[0].decode("utf-8", "replace")
        elif op == 71:
            decos.setdefault(ins[1], {})[ins[2]] = ins[3] if count > 3 else True
        elif op in (20, 21, 22, 23, 24, 28, 29, 32):
            types[ins[1]] = (op,) + tuple(ins[2:])
        elif op == 43:
            consts[ins[2]] = ins[3]
        elif op == 59:
            variables[ins[2]] = (ins[1], ins[3])
        i += count
    out = Interface()
    out.stage = EXECUTION_MODELS.get(model, str(model))
    out.inputs, out.outputs = [], []
    for vid in interface:
        if vid not in variables:
            continue
        ptr, storage = variables[vid]
        if storage not in (SC_INPUT, SC_OUTPUT):
            continue
        is_input = storage == SC_INPUT
        d = decos.get(vid, {})
        v = Var()
        v.patch = DEC_PATCH in d
        v.primitive = DEC_PER_PRIMITIVE in d
        v.builtin = d.get(DEC_BUILTIN)
        v.location = d.get(DEC_LOCATION, -1)
        if v.builtin is None and v.location < 0:
            continue
        name = names.get(vid, "")
        prefix = "in.var." if is_input else "out.var."
        if name.startswith(prefix):
            name = name[len(prefix):]
        m = re.fullmatch(r"(.*?)(\d*)", name)
        v.semantic, v.index = m.group(1).upper(), int(m.group(2) or 0)
        element = types.get(ptr, (0, 0, 0))[2]
        arrayed = not v.patch and ((is_input and out.stage in ("hs", "ds", "gs")) or
                                   (not is_input and out.stage in ("hs", "ms")))
        if arrayed and types.get(element, (0,))[0] in (28, 29):
            element = types[element][1]
        v.locations, v.components, v.kind = 1, 1, "?"
        for _guard in range(8):
            t = types.get(element)
            if not t:
                break
            if t[0] == 28:
                v.locations *= max(consts.get(t[2], 1), 1)
                element = t[1]
            elif t[0] == 24:
                v.locations *= t[2]
                element = t[1]
            elif t[0] == 23:
                v.components = t[2]
                element = t[1]
            else:
                v.kind = {20: "bool", 22: "float"}.get(t[0], "int" if t[0] == 21 and t[2] else "uint")
                break
        (out.inputs if is_input else out.outputs).append(v)
    return out


def link(producer, outputs, consumer, inputs):
    """RelinkInputs: every input of the later stage takes the output with its semantic, index and patch flag.
    -> [(severity, code, element, message)]"""
    issues = []
    for v in inputs:
        if v.builtin is not None:
            continue
        match = next((o for o in outputs if o.builtin is None and o.patch == v.patch and o.index == v.index and
                      o.semantic == v.semantic), None)
        if match is None:
            issues.append(("error", "unwritten", v.label(), f"{consumer} reads {v.label()}, {producer} never writes it"))
            continue
        if v.locations > match.locations or v.components > match.components:
            issues.append(("error", "wider", v.label(), f"{consumer} reads {v.kind}{v.components} x{v.locations}, "
                                                         f"{producer} writes {match.kind}{match.components} x{match.locations}"))
        if v.kind != match.kind:
            issues.append(("warning", "type", v.label(), f"{consumer} reads {v.kind}, {producer} writes {match.kind}"))
    return issues


# ---------------------------------------------------------------------------------------------
# Pipelines: what the source asks for


def split_name_options(name):
    """"file(OPT_A,OPT_B,)" -> ("file", ("OPT_A", "OPT_B")): the options-in-name form the blenders use
    next to addShaderOption (uber_deffer.cpp's tessellation, gpudriven.md's DA_TREE_GD)."""
    base, sep, rest = name.partition("(")
    if not sep:
        return name, ()
    return base, tuple(o.strip() for o in rest.rstrip(")").split(",") if o.strip())


class Pipeline:
    def __init__(self, stages, extras=(), origin="", dynamic=False, gate=None):
        stages = {k: v for k, v in stages.items() if v and v.lower() != "null"}
        # The engine's mesh names: the mesh shader in the vertex slot ("name#ms"), the amplification
        # shader in the geometry slot ("name#as"). Options follow the suffix as CreateShader expects
        # them ("name#ms(OPT,)"); "name(OPT,)#ms" is accepted too.
        for slot, suffix, stage in (("vs", "#ms", "ms"), ("gs", "#as", "as")):
            name = stages.get(slot, "")
            base, sep, rest = name.partition("(")
            if base.lower().endswith(suffix):
                name = base[: -len(suffix)] + sep + rest
            elif name.lower().endswith(suffix):
                name = name[: -len(suffix)]
            else:
                continue
            del stages[slot]
            stages[stage] = name
        options = []
        for s in list(stages):
            base, opts = split_name_options(stages[s])
            if opts:
                stages[s] = base
                options += [o for o in opts if o not in options]
        self.stages = stages
        self.extras = tuple(extras) + tuple(o for o in options if o not in extras)
        self.origins = [origin] if origin else []
        self.dynamic = dynamic
        # Set when every call site that builds it sits behind a switch listed in GATES.
        self.gate = gate

    def key(self):
        return tuple(self.stages.get(s, "").lower() for s in STAGES) + (self.extras,)

    def title(self):
        names = [f"{self.stages[s]}.{s}" for s in STAGES if s in self.stages]
        extra = f"  [{','.join(self.extras)}]" if self.extras else ""
        return " -> ".join(names) + extra


def strip_cpp_comments(text):
    out, i, n = [], 0, len(text)
    while i < n:
        if text.startswith("//", i):
            j = text.find("\n", i)
            i = n if j < 0 else j
        elif text.startswith("/*", i):
            j = text.find("*/", i + 2)
            j = n if j < 0 else j
            out.append("\n" * text.count("\n", i, j))
            i = j + 2
        elif text[i] in "\"'":
            q, j = text[i], i + 1
            while j < n and text[j] != q and text[j] != "\n":
                j += 2 if text[j] == "\\" else 1
            out.append(text[i:j + 1])
            i = j + 1
        else:
            out.append(text[i])
            i += 1
    return "".join(out)


def eval_condition(expr, macros):
    expr = re.sub(r"defined\s*\(\s*(\w+)\s*\)", lambda m: "1" if m.group(1) in macros else "0", expr)
    expr = re.sub(r"defined\s+(\w+)", lambda m: "1" if m.group(1) in macros else "0", expr)
    expr = re.sub(r"__has_include\s*\([^)]*\)", "1", expr)

    def ident(m):
        v = macros.get(m.group(0), "0")
        return str(v) if v != "" else "1"

    expr = re.sub(r"\b[A-Za-z_]\w*\b", ident, expr)
    expr = expr.replace("&&", " and ").replace("||", " or ")
    expr = re.sub(r"!(?!=)", " not ", expr)
    try:
        return bool(eval(expr, {"__builtins__": {}}, {}))  # noqa: S307 - digits and operators only
    except Exception:  # noqa: BLE001
        return True


def active_cpp(text, macros):
    """Blank out what the preprocessor drops, keep the line numbers."""
    lines = text.split("\n")
    out, stack, active = [], [], True
    i = 0
    while i < len(lines):
        line = lines[i]
        m = re.match(r"\s*#\s*(if|ifdef|ifndef|elif|else|endif)\b(.*)", line)
        if not m:
            out.append(line if active else "")
            i += 1
            continue
        expr = m.group(2)
        skip = 1
        while expr.rstrip().endswith("\\") and i + skip < len(lines):
            expr = expr.rstrip()[:-1] + " " + lines[i + skip]
            skip += 1
        kw = m.group(1)
        if kw in ("if", "ifdef", "ifndef"):
            name = expr.strip().split()[0] if expr.strip() else ""
            cond = (eval_condition(expr, macros) if kw == "if" else
                    (name in macros) if kw == "ifdef" else (name not in macros))
            stack.append([active, cond])
            active = active and cond
        elif kw == "elif" and stack:
            parent, taken = stack[-1]
            cond = not taken and eval_condition(expr, macros)
            stack[-1][1] = taken or cond
            active = parent and cond
        elif kw == "else" and stack:
            parent, taken = stack[-1]
            active = parent and not taken
            stack[-1][1] = True
        elif kw == "endif" and stack:
            active = stack.pop()[0]
        out.extend([""] * skip)
        i += skip
    return "\n".join(out)


def cpp_literal(arg):
    """The value of an argument made only of string literals (and DELIMITER), else None."""
    arg = arg.strip()
    parts = re.split(r'("(?:[^"\\\n]|\\.)*")', arg)
    value, seen = [], False
    for part in parts:
        if part.startswith('"'):
            value.append(re.sub(r"\\(.)", r"\1", part[1:-1]))
            seen = True
        elif part.strip() == "DELIMITER":
            value.append("\\")
        elif part.strip():
            return None
    return "".join(value) if seen else None


def cpp_alternatives(arg):
    """`cond ? "a" : "b"` -> ["a", "b"]; a plain literal -> [it]; anything else -> None."""
    lit = cpp_literal(arg)
    if lit is not None:
        return [lit]
    m = re.fullmatch(r"\s*[^?]+\?\s*(\"[^\"]*\")\s*:\s*(\"[^\"]*\")\s*", arg)
    if m:
        return [cpp_literal(m.group(1)), cpp_literal(m.group(2))]
    return None


def cpp_bool(arg):
    a = arg.strip()
    if a in ("true", "TRUE", "1"):
        return (True,)
    if a in ("false", "FALSE", "0", "nullptr", "NULL"):
        return (False,)
    return (False, True)


def split_args(text):
    args, depth, cur, i = [], 0, [], 0
    while i < len(text):
        c = text[i]
        if c == '"':
            j = i + 1
            while j < len(text) and text[j] != '"':
                j += 2 if text[j] == "\\" else 1
            cur.append(text[i:j + 1])
            i = j + 1
            continue
        if c in "([{":
            depth += 1
        elif c in ")]}":
            depth -= 1
        if c == "," and depth == 0:
            args.append("".join(cur))
            cur = []
        else:
            cur.append(c)
        i += 1
    if cur:
        args.append("".join(cur))
    return [a.strip() for a in args]


def call_args(text, start):
    depth, j = 1, start
    while depth and j < len(text):
        c = text[j]
        if c == "(":
            depth += 1
        elif c == ")":
            depth -= 1
        elif c == '"':
            j += 1
            while j < len(text) and text[j] != '"':
                j += 2 if text[j] == "\\" else 1
        j += 1
    return text[start:j - 1]


# Calls whose names are built out of variables the source pins down a few lines above. Read off the
# code; the key is (file, the call's own argument text), the value every real combination.
DYNAMIC_PASSES = {
    # Blender_tree_deferred.cpp: tvs_s is the *_aref shadow VS exactly when oBlend is set, and that
    # is the branch with the aref PS; the other branch has no PS at all.
    ("blender_tree_deferred.cpp", ("tvs_s", '"shadow_direct_base_aref"')):
        [("shadow_direct_tree_aref", "shadow_direct_base_aref"), ("shadow_direct_tree_s_aref", "shadow_direct_base_aref")],
    ("blender_tree_deferred.cpp", ("tvs_s", '"shadow_direct_base"')):
        [("shadow_direct_tree", "shadow_direct_base"), ("shadow_direct_tree_s", "shadow_direct_base")],
    ("blender_tree_deferred.cpp", ("tvs_s", '"null"')):
        [("shadow_direct_tree", "null"), ("shadow_direct_tree_s", "null")],
    # Forward-rendered models: vsname = psname = "<literal>" right before the call.
    ("blender_model_ebb_deferred.cpp", ("vsname", "psname")): [("model_env_lq", "model_env_lq")],
    ("blender_deffer_model.cpp", ("vsname", "psname")): [("model_def_lq", "model_def_lq")],
    # r2_rendertarget.cpp: the sun's pixel shader of each element.
    ("r2_rendertarget.cpp", ('"accum_sun"', "k_pixel[C.iElement]")):
        [("accum_sun", "accum_sun_all_light"), ("accum_sun", "accum_sun_all_seam")],
}
# uber_deffer's vertex spec when the caller passes a variable (tvs = oNotAnTree ? "tree_s" : "tree").
DYNAMIC_VSPEC = {("blender_tree_deferred.cpp", "tvs"): ["tree", "tree_s"]}

# The recorder's own forwarding calls and the uber functions' insides are not call sites.
FORWARDERS = ("blender_recorder", "resourcemanager_scripting", "uber_deffer.cpp")

# A call that sits right under one of these conditions builds a pipeline only behind a legacy switch.
# Such a pipeline is still checked, but reported apart and not counted: its pixel shader was never
# written for the vertex shader the switch pairs it with, so there is no linkage to keep.
GATES = (
    (re.compile(r"if\s*\(\s*RImplementation\.o\.oldshadowcascades\s*\)\s*$"),
     "old shadow cascades only (r2_shadow_cascede_old, or a shader pack whose accum_sun_near.ps takes "
     "v2p_TL2uv - ours takes v2p_volume): the pixel shader expects accum_sun.vs's volume data, and "
     "the TL2uv quad hands it the jitter coordinates as tc.w"),
)

TESS_METHODS = (("TESS_PN",), ("TESS_HM",), ("TESS_PN", "TESS_HM"))

# Pipelines built in code the collectors cannot read (names put together at run time, passes created by
# a feature's own file).
EXTRA_PIPELINES = []
# The GPU-driven trees (da_gpu_trees.cpp) pair every tree pass's pixel shader with its vertex shader
# compiled again with DA_TREE_GD; the outputs are the same as the plain variant's.
# Every tree pipeline of Blender_tree_deferred.cpp (uber_deffer: flat/bump, detail, HQ; base, aref,
# atoc; steep and detail-bump pixel shaders) and its two shadow casters.
_gd_pairs = [("shadow_direct_tree", "null"), ("shadow_direct_tree_aref", "shadow_direct_base_aref")]
for _pspec in ("base", "base_aref", "base_atoc", "base_atoc_aref"):
    for _d in ("", "_d"):
        _gd_pairs.append((f"deffer_tree_flat{_d}", f"deffer_{_pspec}_flat{_d}"))
    _gd_pairs.append(("deffer_tree_bump", f"deffer_{_pspec}_bump"))
    for _kind in ("bump", "steep"):
        _gd_pairs.append(("deffer_tree_bump-hq", f"deffer_{_pspec}_{_kind}-hq"))
        for _d in ("_d", "_db"):
            _gd_pairs.append(("deffer_tree_bump_d-hq", f"deffer_{_pspec}_{_kind}{_d}-hq"))
# Put together like uber_deffer's names: a combination the content never builds has no file (dynamic).
for _vs, _ps in _gd_pairs:
    EXTRA_PIPELINES.append(Pipeline({"vs": f"{_vs}(DA_TREE_GD,)", "ps": _ps}, (), "da_gpu_trees.cpp", dynamic=True))
# Mesh-shader grass (Blender_detail_still_deferred.cpp, uber_deffer.cpp): detail elements 2 (wave) and 3
# (still) pair the grass mesh shader and its amplification shader with the detail pixel shader, the names as
# the engine spells them.
for _ms in ("deffer_detail_mesh#ms(DETAIL_WAVE,)", "deffer_detail_mesh#ms"):
    EXTRA_PIPELINES.append(Pipeline({"vs": _ms, "gs": "deffer_detail_cull#as", "ps": "deffer_base_aref_flat"}, (),
                                    "Blender_detail_still_deferred.cpp"))
# Elements 4 (wave) and 5 (still): the shadow-pass variants with the depth-only pixel shader.
for _ms in ("deffer_detail_mesh#ms(DETAIL_WAVE,DETAIL_DEPTH,)", "deffer_detail_mesh#ms(DETAIL_DEPTH,)"):
    EXTRA_PIPELINES.append(Pipeline({"vs": _ms, "gs": "deffer_detail_cull#as", "ps": "deffer_detail_mesh_depth"}, (),
                                    "Blender_detail_still_deferred.cpp"))


def lightmapped(tree, vspec):
    """Only level geometry carries a lightmap (a third texture named lmap*); a spec the content
    never lightmaps has no deffer_<spec>_lmh_* shader at all, and then its tessellated variant
    never gets USE_LM_HEMI either."""
    return (False, True) if any(n.startswith(f"deffer_{vspec}_lmh") for n in tree.files) else (False,)


def uber_deffer(tree, hq, vspec, pspec, aref, tessellated, origin):
    """Mirror of uber_deffer.cpp: every name pair it can put together, with its defines."""
    for lmap in lightmapped(tree, vspec):
        for bump in (False, True):
            for dd, db in ((False, False), (True, False), (False, True), (True, True)):
                for has_db in ((False, True) if db else (False,)):
                    for steep in (False, True):
                        vs = f"deffer_{vspec}{'_lmh' if lmap else ''}"
                        ps = f"deffer_{pspec}{'_lmh' if lmap else ''}{'_aref' if aref else ''}"
                        if not bump:
                            vs += "_flat"
                            ps += "_flat"
                            if hq and (dd or db):
                                vs += "_d"
                                ps += "_d"
                            # The flat "_steep" probe (FS.exist on $game_shaders$ itself, outside r3)
                            # never finds a file, so that suffix is never added.
                        else:
                            vs += "_bump"
                            ps += "_steep" if hq and steep else "_bump"
                            if hq and (dd or db):
                                vs += "_d"
                                ps += "_db" if has_db else "_d"
                        if bump and hq:
                            vs += "-hq"
                            ps += "-hq"
                        yield Pipeline({"vs": vs, "ps": ps}, (), origin, True)
                        if bump and hq and tessellated:
                            for method in TESS_METHODS:
                                extras = method + (("USE_LM_HEMI",) if lmap else ()) + \
                                    (("USE_TDETAIL",) if dd else ()) + (("USE_TDETAIL_BUMP",) if db else ())
                                yield Pipeline({"vs": f"deffer_{vspec}_bump", "hs": "dx11\\tess", "ds": "dx11\\tess",
                                                "ps": f"deffer_{pspec}{'_aref' if aref else ''}_bump"},
                                               extras, origin + " [tessellated]", True)


def uber_shadow(tree, vspec, tessellated, origin):
    yield Pipeline({"vs": "shadow_direct_base", "ps": "dumb"}, (), origin, True)
    if tessellated:
        for lmap in lightmapped(tree, vspec):
            for dd, db in ((False, False), (True, False), (False, True), (True, True)):
                for method in TESS_METHODS:
                    extras = method + (("USE_LM_HEMI",) if lmap else ()) + \
                        (("USE_TDETAIL",) if dd else ()) + (("USE_TDETAIL_BUMP",) if db else ())
                    yield Pipeline({"vs": f"deffer_{vspec}_bump", "hs": "dx11\\tess", "ds": "dx11\\tess_shadow",
                                    "ps": "dumb"}, extras, origin + " [tessellated]", True)


def cpp_sources():
    cmake = (VULKAN_SOURCES / "sources.cmake").read_text("utf-8", errors="replace")
    files = [(VULKAN_SOURCES / f).resolve() for f in re.findall(r'"\$\{CMAKE_CURRENT_LIST_DIR\}/([^"]+)"', cmake)]
    return [p for p in dict.fromkeys(files) if p.suffix in (".cpp", ".h") and p.exists()]


def member_passes(members, texts, unresolved):
    """r_Pass(m_vs, m_ps) of a blender class: every instance's constructor arguments, mapped through the
    constructor's initializer list (CBlender_da_grass_draw b_blade("da_grass_blade", "da_grass_blade", false))."""
    found = []
    for cls, args, origin in members:
        params, inits = None, {}
        instances = []
        for rel, text in texts:
            ctor = re.search(rf"\b{cls}\s*\(([^)]*)\)\s*:([^{{]*)\{{", text)
            if ctor and params is None:
                params = [p.split()[-1].strip("&*") for p in split_args(ctor.group(1)) if p.split()]
                inits = {k: v.strip() for k, v in re.findall(r"(\w+)\s*\(([^()]*)\)", ctor.group(2))}
            for decl in re.finditer(rf"\b{cls}\s+(?=\w+\s*\()", text):
                end = text.find(";", decl.end())
                body, j = text[decl.end():end], 0
                for d in re.finditer(r"(\w+)\s*\(", body):
                    if d.start() < j:
                        continue
                    inner = call_args(body, d.end())
                    j = d.end() + len(inner) + 1
                    line = text.count("\n", 0, decl.start()) + 1
                    instances.append((split_args(inner), f"{rel}:{line}"))
        if params is None or not instances:
            unresolved.append(f"{origin}: r_Pass({', '.join(args)}) of {cls}")
            continue
        for values, where in instances:
            names = []
            for a in args:
                lit = cpp_literal(a)
                if lit is None:
                    param = inits.get(a)
                    k = params.index(param) if param in params else -1
                    lit = cpp_literal(values[k]) if 0 <= k < len(values) else None
                names.append(lit)
            if None in names:
                unresolved.append(f"{where}: {cls}({', '.join(values)})")
                continue
            found.append(Pipeline({"vs": names[0], "ps": names[1]}, (), f"{origin} ({where})"))
    return found


def collect_cpp(tree, macros, unresolved):
    calls = re.compile(r"\b(r_Pass|r_TessPass|PassSET_Shaders|uber_deffer|uber_shadow)\s*\(")
    found, members, texts = [], [], []
    for path in cpp_sources():
        rel = path.relative_to(REPO).as_posix()
        base = path.name.lower()
        if any(f in base for f in FORWARDERS):
            continue
        raw = path.read_text("utf-8", errors="replace")
        text = active_cpp(strip_cpp_comments(raw), macros)
        texts.append((rel, text))
        tessellated = re.search(r"\bTessMethod\s*=", text) is not None
        for m in calls.finditer(text):
            head = text[max(0, m.start() - 16):m.start()]
            if head.rstrip().endswith("::") or re.search(r"\b(void|IC)\s*$", head):
                continue
            args = split_args(call_args(text, m.end()))
            line = text.count("\n", 0, m.start()) + 1
            origin = f"{rel}:{line}"
            fn = m.group(1)
            if fn in ("uber_deffer", "uber_shadow"):
                if fn == "uber_shadow":
                    specs = cpp_alternatives(args[1]) or DYNAMIC_VSPEC.get((base, args[1]))
                    if not specs:
                        unresolved.append(f"{origin}: uber_shadow({', '.join(args)})")
                        continue
                    for spec in specs:
                        found.extend(uber_shadow(tree, spec, tessellated, f"{origin} uber_shadow({spec})"))
                    continue
                vspecs = cpp_alternatives(args[2]) or DYNAMIC_VSPEC.get((base, args[2]))
                pspecs = cpp_alternatives(args[3]) or DYNAMIC_VSPEC.get((base, args[3]))
                if not vspecs or not pspecs:
                    unresolved.append(f"{origin}: uber_deffer({', '.join(args)})")
                    continue
                for hq in cpp_bool(args[1]):
                    for aref in cpp_bool(args[4]):
                        for vspec in vspecs:
                            for pspec in pspecs:
                                label = f"{origin} uber_deffer(hq={int(hq)}, {vspec}, {pspec}, aref={int(aref)})"
                                found.extend(uber_deffer(tree, hq, vspec, pspec, aref, tessellated, label))
                continue
            if fn == "r_TessPass":
                order = ("vs", "hs", "ds", "gs", "ps")
                names = [cpp_alternatives(a) for a in args[:5]]
            elif fn == "PassSET_Shaders":
                order = ("vs", "ps", "gs", "hs", "ds")
                names = [cpp_alternatives(a) for a in args[:5]]
            else:
                # r_Pass(vs, ps, bFog...) or r_Pass(vs, gs, ps, bFog...): the third argument is a
                # name only in the second form.
                third = cpp_alternatives(args[2]) if len(args) > 2 else None
                if third is not None:
                    order, names = ("vs", "gs", "ps"), [cpp_alternatives(a) for a in args[:3]]
                else:
                    order, names = ("vs", "ps"), [cpp_alternatives(a) for a in args[:2]]
            if None not in names[:len(order)]:
                before = re.sub(r"\w+\s*(\.|->)\s*$", "", text[max(0, m.start() - 300):m.start()])
                gate = next((why for cond, why in GATES if cond.search(before)), None)
                for combo in itertools.product(*names[:len(order)]):
                    found.append(Pipeline(dict(zip(order, combo)), (), origin, gate=gate))
                continue
            combos = DYNAMIC_PASSES.get((base, tuple(args[:2])))
            if combos:
                for vs, ps in combos:
                    found.append(Pipeline({"vs": vs, "ps": ps}, (), f"{origin} ({args[0]}={vs})", True))
                continue
            # A blender that keeps its shader names in members: its instances name them.
            owner = None
            if fn == "r_Pass" and all(re.fullmatch(r"m_\w+", a) or cpp_literal(a) is not None for a in args[:2]):
                owner = list(re.finditer(r"\b(?:class|struct)\s+(\w+)", text[:m.start()]))
            if owner:
                members.append((owner[-1].group(1), args[:2], origin))
            else:
                unresolved.append(f"{origin}: {fn}({', '.join(args)})")
    found += member_passes(members, texts, unresolved)
    return found


def strip_lua_comments(text):
    text = re.sub(r"--\[(=*)\[.*?\]\1\]", lambda m: "\n" * m.group(0).count("\n"), text, flags=re.S)
    out = []
    for line in text.split("\n"):
        i, q = 0, None
        while i < len(line):
            c = line[i]
            if q:
                if c == "\\":
                    i += 1
                elif c == q:
                    q = None
            elif c in "\"'":
                q = c
            elif line.startswith("--", i):
                line = line[:i]
                break
            i += 1
        out.append(line)
    return "\n".join(out)


def lua_literal(arg):
    m = re.fullmatch(r"\s*([\"'])((?:\\.|(?!\1).)*)\1\s*", arg)
    return re.sub(r"\\(.)", r"\1", m.group(2)) if m else None


def collect_lua(tree, unresolved):
    found = []
    for name in tree.names(".s"):
        path, tag = tree.lookup(name)
        text = strip_lua_comments(path.read_text("utf-8", errors="replace"))
        for m in re.finditer(r":\s*begin\s*\(", text):
            args = split_args(call_args(text, m.end()))
            line = text.count("\n", 0, m.start()) + 1
            origin = f"{name} ({tag}):{line}"
            names = [lua_literal(a) for a in args]
            if None in names or len(names) not in (2, 3):
                unresolved.append(f"{origin}: begin({', '.join(args)})")
                continue
            order = ("vs", "ps") if len(names) == 2 else ("vs", "gs", "ps")
            found.append(Pipeline(dict(zip(order, names)), (), origin))
    return found


# ---------------------------------------------------------------------------------------------
# Compilation, cached per (file, entry, the defines its include closure can see)


class Built:
    __slots__ = ("iface", "digest", "error", "missing")

    def __init__(self, iface=None, digest=None, error=None, missing=False):
        self.iface, self.digest, self.error, self.missing = iface, digest, error, missing


class Once:
    """A value computed by the first thread that asks for it; the others wait for it."""

    def __init__(self):
        self.lock = threading.Lock()
        self.cells = {}

    def get(self, key, make):
        with self.lock:
            cell = self.cells.get(key)
            mine = cell is None
            if mine:
                cell = self.cells[key] = [threading.Event(), None]
        if mine:
            try:
                cell[1] = make()
            finally:
                cell[0].set()
        else:
            cell[0].wait()
        return cell[1]


INCLUDE = re.compile(rb'^[ \t]*#[ \t]*include[ \t]*["<]([^">\r\n]+)[">]', re.M)
PRAGMA_2021 = re.compile(rb'^[ \t]*#[ \t]*pragma[ \t]+hlsl[ \t]+2021\b', re.M)
IDENT = re.compile(rb"[A-Za-z_]\w*")


class Builder:
    def __init__(self, dxc, tree, model, wave_lanes, min16, on_spirv=None):
        """on_spirv(digest, bytes) sees every module compiled."""
        self.dxc, self.tree, self.model, self.on_spirv = dxc, tree, model, on_spirv
        self.macros = engine_macros(model, wave_lanes, min16)
        self.wave_lanes, self.min16 = wave_lanes, min16
        self._tokens = Once()
        self._built = Once()

    def tokens(self, path, native=False):
        """Every identifier of the file and of every file it can include (conditions ignored): a define named
        nowhere in them cannot change what the file compiles to."""
        return self._tokens.get((path, native), lambda: self._closure(path, native))[0]

    def language(self, path, native=False):
        """The language the files state (gvk_shader_compile.cpp StatedLanguage): 2021 when the file and every file
        it can include carry "#pragma hlsl 2021", else 2018."""
        return self._tokens.get((path, native), lambda: self._closure(path, native))[1]

    def _closure(self, path, native):
        seen, todo, words, language = set(), [path], set(), 2021
        while todo:
            p = todo.pop()
            if p in seen:
                continue
            seen.add(p)
            data = self.tree.text(p)
            if data is None:
                continue
            words.update(IDENT.findall(data))
            if not PRAGMA_2021.search(data):
                language = 2018
            folder = p.rsplit("/", 1)[0] + "/" if "/" in p else ""
            for inc in INCLUDE.findall(data):
                name = inc.decode("latin-1")
                for candidate in (normalize(folder + name), normalize(name)):
                    if self.tree.lookup(candidate):
                        todo.append(candidate.lower())
                        break
                    if not native and candidate.lower().startswith("r3/") and self.tree.lookup(candidate[3:]):
                        todo.append(candidate[3:].lower())
                        break
        return frozenset(w.decode() for w in words), language

    def build(self, stage, name, defines):
        """One stage as CreateShader compiles it. defines: "NAME=value" strings (the engine's options)."""
        base = name.split("(")[0]
        path = f"{base}.{stage}".replace("\\", "/").lower()
        text = self.tree.text(path)
        if text is None:
            return Built(missing=True)
        entry = "main"
        if stage == "vs":
            for legacy in (b"main_vs_1_1", b"main_vs_2_0"):
                if legacy in text:
                    entry = legacy.decode()
                    break
        elif stage == "ps":
            for legacy in (b"main_ps_1_1", b"main_ps_1_2", b"main_ps_1_3", b"main_ps_1_4", b"main_ps_2_0"):
                if legacy in text:
                    entry = legacy.decode()
                    break
        tokens = self.tokens(path)
        pairs = tuple(tuple(d.split("=", 1)) if "=" in d else (d, "1") for d in defines)
        seen = tuple(sorted(p for p in pairs if p[0] in tokens))
        key = (path, entry, stage, seen)
        return self._built.get(key, lambda: self._compile(path, text, entry, stage, pairs))

    def unique(self):
        return len(self._built.cells)

    def _digest(self, spirv):
        digest = hashlib.sha256(spirv).hexdigest()
        if self.on_spirv:
            self.on_spirv(digest, spirv)
        return digest

    def _compile(self, path, text, entry, stage, pairs):
        mesh = stage in MESH_STAGES
        if mesh and self.model < MESH_MIN_MODEL:
            return Built(error="mesh and amplification shaders need shader model 6.5")
        leaf = path.rsplit("/", 1)[-1]
        spirv, msg = self.dxc.compile(text, leaf, entry, engine_target(stage, self.model),
                                      2021 if mesh else self.language(path), pairs + self.macros, ENGINE_ARGS)
        if spirv is None:
            return Built(error=first_error(msg))
        try:
            iface = spirv_interface(spirv)
        except (ValueError, struct.error) as e:
            return Built(error=f"unreadable SPIR-V: {e}")
        return Built(iface=iface, digest=self._digest(spirv))

    def build_native(self, path, defines, target="cs_6_5", entry="main"):
        """A native pass as da_dxc_compile_native compiles it (the ray tracing passes: no 16-bit types)."""
        path = normalize(path)
        text = self.tree.text(path)
        if text is None:
            return Built(missing=True)
        model = int(target.split("_")[1]) * 16 + int(target.split("_")[2])
        macros = [tuple(d.split("=", 1)) if "=" in d else (d, "1") for d in defines]
        macros += [("GRIZZLY_DXC", "1"), ("GRIZZLY_VULKAN", "1"), ("GRIZZLY_SM", f"{model:X}")]
        if self.wave_lanes:
            macros.append(("GRIZZLY_WAVE_LANES", str(self.wave_lanes)))
        # Native passes keep min16 with -dxc_plain.
        macros += [("GRIZZLY_MIN16", "1"), ("SMAP_ARRAY", "1")]
        key = ("native", path, entry, target, tuple(macros))
        return self._built.get(key, lambda: self._finish(
            self.dxc.compile(text, path, entry, target, 2021, tuple(macros), NATIVE_ARGS, native=True)))

    def build_loading(self, path):
        """A pixel shader as the loading screen compiles it (gvk_loading.cpp compile): no engine macros, no
        optimisation flag, includes from r3 alone."""
        path = normalize(path)
        text = self.tree.text(path)
        if text is None:
            return Built(missing=True)
        key = ("loading", path)
        return self._built.get(key, lambda: self._finish(
            self.dxc.compile(text, path.rsplit("/", 1)[-1], "main", "ps_6_0", self.language(path, True), (),
                             ENGINE_ARGS, native=True, optimize=False)))

    def _finish(self, compiled):
        spirv, msg = compiled
        return Built(digest=self._digest(spirv)) if spirv is not None else Built(error=first_error(msg))


def uses_skinning(tree, vs):
    hit = tree.lookup(vs.split("(")[0] + ".vs")
    if not hit:
        return False
    text = hit[0].read_text("utf-8", errors="replace")
    return bool(re.search(r"SKIN_0|skin\.h|deffer_model_", text)) or vs.lower().startswith("deffer_model_")


def define_sets(perms, skins=SKINS[:1], extras=()):
    """(label, permutation, defines) for every permutation x (bare, +game) x skinning mode."""
    for perm, perm_defs in perms:
        for game in (False, True):
            game_defs = GAME_COMMON + GAME[perm] if game else ()
            for skin in skins:
                defines = tuple(f"{k}={v}" for k, v in ALWAYS) + perm_defs + game_defs + \
                    (f"{skin}=1",) + tuple(f"{e}=1" for e in extras)
                label = perm + ("+game" if game else "") + (f":{skin}" if skin != "SKIN_NONE" else "")
                yield label, perm, defines


def variants(pipeline, tree, perms):
    skins = SKINS if "vs" in pipeline.stages and uses_skinning(tree, pipeline.stages["vs"]) else SKINS[:1]
    return define_sets(perms, skins, pipeline.extras)


def check_pipeline(builder, pipeline, label, perm, defines):
    """-> (issues, compile problems, missing files, files replaced by the stub, note). note is None or
    (kind, text): "unavailable" a mesh pipeline the session's shader model cannot build."""
    order = [s for s in STAGES if s in pipeline.stages]
    mesh = any(s in MESH_STAGES for s in order)
    if mesh and builder.model < MESH_MIN_MODEL:
        return [], [], [], [], ("unavailable", f"shader model {builder.model >> 4}.{builder.model & 0xF} "
                                               "has no mesh shaders")
    built = {s: builder.build(s, pipeline.stages[s], defines) for s in order}
    # CreateShader falls back to stub_default.<stage> for a file that is not there (mesh stages have no
    # stand-in), so a name the source spells out still makes a pipeline - with the stub in it. Put-together
    # names with no file are combinations the content never asks for.
    stubbed = []
    if not pipeline.dynamic:
        for s in order:
            if built[s].missing and s not in MESH_STAGES:
                stubbed.append(f"{pipeline.stages[s]}.{s}")
                built[s] = builder.build(s, "stub_default", defines)
    missing = [f"{pipeline.stages[s]}.{s}" for s in order if built[s].missing]
    problems = []
    for s in order:
        b = built[s]
        if b.error:
            fname = pipeline.stages[s].split("(")[0].split("\\")[-1].lower() + "." + s
            if any(fname == k and fnmatch.fnmatchcase(perm, p) for k, p in KNOWN_UNBUILDABLE):
                continue
            problems.append(f"{pipeline.stages[s]}.{s}: {b.error}")
    if missing or any(built[s].iface is None for s in order):
        return [], problems, missing, stubbed, None
    issues = []
    for a, b in zip(order, order[1:]):
        # An amplification shader hands the mesh shader a payload, not an interface.
        if a == "as":
            continue
        tag = f"{a.upper()}->{b.upper()}" + ("(stub)" if {a, b} & {x.rsplit(".", 1)[1] for x in stubbed} else "")
        for issue in link(a, built[a].iface.outputs, b, built[b].iface.inputs):
            issues.append((tag,) + issue)
    return issues, problems, missing, stubbed, None


def compress_labels(labels, run):
    """A permutation list short enough to read. Labels are Perm[+game][:SKIN_n]; a group whose every
    skinning mode is hit collapses to its permutation, a permutation hit with and without the game defines to
    its bare name."""
    hit, ran = set(labels), list(dict.fromkeys(run))
    if hit >= set(ran):
        return "every permutation"
    groups = {}
    for label in ran:
        perm, _, _skin = label.partition(":")
        groups.setdefault(perm, []).append(label)
    entries = []
    for perm, members in groups.items():
        got = [m for m in members if m in hit]
        if got:
            text = perm if len(got) == len(members) else ", ".join(got)
            entries.append((perm, text, len(got) == len(members)))
    names = {p for p, _, full in entries if full}
    out = []
    for p, text, full in entries:
        base = p.replace("+game", "")
        if p.endswith("+game") and full and base in names:
            continue
        out.append(f"{base} (both)" if not p.endswith("+game") and full and f"{base}+game" in names else text)
    return ", ".join(out)


def collect(tree):
    """Every pipeline of the module, one entry per stage combination with all its origins."""
    unresolved = []
    sources = collect_cpp(tree, {"NDEBUG": "1"}, unresolved) + collect_lua(tree, unresolved) + EXTRA_PIPELINES
    pipelines = {}
    for p in sources:
        k = p.key()
        if k in pipelines:
            for o in p.origins:
                if o not in pipelines[k].origins:
                    pipelines[k].origins.append(o)
            pipelines[k].dynamic = pipelines[k].dynamic and p.dynamic
            if not (pipelines[k].gate and p.gate):
                pipelines[k].gate = None
        else:
            pipelines[k] = p
    return pipelines, unresolved


def session_model(text):
    major, _, minor = text.replace(".", "_").partition("_")
    return min(int(major) * 16 + int(minor), ENGINE_MODEL_CAP)


def main():
    ap = argparse.ArgumentParser(description=__doc__.split("\n\n")[0])
    ap.add_argument("--unpack", type=pathlib.Path, default=DEFAULT_UNPACK)
    ap.add_argument("--loose", type=pathlib.Path, default=DEFAULT_LOOSE)
    ap.add_argument("--filter", default="", help="only pipelines with a stage name containing this")
    ap.add_argument("--perm", default="", help="only this permutation (PERMS names)")
    ap.add_argument("--jobs", type=int, default=os.cpu_count() or 4)
    ap.add_argument("--list", action="store_true", help="print the pipelines and their origins, compile nothing")
    ap.add_argument("--dump", metavar="NAME.STAGE", help="print one shader's interface (e.g. da_taa.ps) and exit")
    ap.add_argument("--no-warnings", action="store_true")
    ap.add_argument("--verbose", action="store_true")
    ap.add_argument("--sm", default="6_6", help="the device's shader model (the engine caps it at 6.6)")
    ap.add_argument("--wave-lanes", type=int, default=32, help="GRIZZLY_WAVE_LANES (0 = a device without wave ops)")
    ap.add_argument("--plain", action="store_true", help="the -dxc_plain session: no wave and no min16 paths")
    ap.add_argument("--dxc-dir", type=pathlib.Path, default=DEFAULT_DXC_DIR)
    args = ap.parse_args()
    tree = Tree(args.unpack, args.loose)
    if not tree.files:
        sys.exit(f"no shader tree under {args.unpack} / {args.loose}")
    pipelines, unresolved = collect(tree)
    selected = [p for p in pipelines.values()
                if ("ps" in p.stages or "ms" in p.stages) and
                (not args.filter or any(args.filter.lower() in n.lower() for n in p.stages.values()))]
    if args.list:
        for p in sorted(selected, key=lambda p: p.title().lower()):
            print(p.title())
            for o in p.origins[:6]:
                print(f"    {o}")
            if len(p.origins) > 6:
                print(f"    ... {len(p.origins) - 6} more")
        for u in unresolved:
            print(f"UNRESOLVED  {u}")
        return 0
    dxc = Dxc(tree, args.dxc_dir)
    model = session_model(args.sm)
    builder = Builder(dxc, tree, model, 0 if args.plain else args.wave_lanes, not args.plain)
    perms = [p for p in PERMS if not args.perm or p[0].lower() == args.perm.lower()]
    if args.dump:
        name, _, stage = args.dump.rpartition(".")
        seen = {}
        for label, _perm, defines in define_sets(perms):
            b = builder.build(stage, name, defines)
            if b.missing or b.iface is None:
                print(f"{label}: {'missing' if b.missing else b.error}")
                continue
            text = [f"  {title:<4} {v.describe()}" for title, vs in (("in", b.iface.inputs), ("out", b.iface.outputs))
                    for v in vs]
            seen.setdefault("\n".join(text), []).append(label)
        for text, labels in seen.items():
            print(", ".join(labels))
            print(text)
        return 0
    jobs = []
    for p in selected:
        for label, perm, defines in variants(p, tree, perms):
            jobs.append((p, label, perm, defines))
    print(f"{len(selected)} pipeline(s), {len(jobs)} stage combination(s) to link; DXC {args.dxc_dir}, "
          f"SM {model >> 4}.{model & 0xF}" + (", plain" if args.plain else f", {args.wave_lanes} wave lanes, min16"),
          flush=True)
    results = {}
    with concurrent.futures.ThreadPoolExecutor(max_workers=max(1, args.jobs)) as pool:
        futures = {pool.submit(check_pipeline, builder, *job): job for job in jobs}
        for fut in concurrent.futures.as_completed(futures):
            p, label, _perm, _defines = futures[fut]
            results.setdefault(p.key(), []).append((label, fut.result()))
    order = [label for _, label, _, _ in jobs]
    order = sorted(set(order), key=order.index)
    errors = 0
    broken, gated, warned, compile_fail, missing_literal, missing_dynamic, notes = [], [], [], {}, {}, {}, {}
    for p in selected:
        per = results.get(p.key(), [])
        run = sorted((label for label, _ in per), key=order.index)
        grouped = {}
        for label, (issues, problems, missing, stubbed, note) in per:
            if note:
                notes.setdefault((p.title(), note[1]), [[], run])[0].append(label)
            for issue in issues:
                grouped.setdefault(issue, []).append(label)
            for prob in problems:
                compile_fail.setdefault((p.title(), prob), [[], run])[0].append(label)
            if missing:
                missing_dynamic.setdefault(p.title(), set()).update(missing)
            if stubbed:
                missing_literal.setdefault(p.title(), set()).update(stubbed)
        errs = {k: v for k, v in grouped.items() if k[1] == "error"}
        warns = {k: v for k, v in grouped.items() if k[1] != "error"}
        if errs and p.gate:
            gated.append((p, errs, run))
        elif errs:
            broken.append((p, errs, run))
            errors += len(errs)
        if warns:
            warned.append((p, warns, run))

    def show(p, issues, run):
        print(f"{p.title()}")
        # One permutation line per distinct set, the issues that share it underneath.
        by_labels = {}
        for issue, labels in issues.items():
            by_labels.setdefault(compress_labels(labels, run), []).append(issue)
        for where, group in by_labels.items():
            print(f"    in {where}:")
            for link_name, _sev, code, elem, msg in sorted(group, key=lambda i: (i[0], i[3], i[2])):
                print(f"      {link_name:<8} {elem:<14} {code:<9} {msg}")
        for o in p.origins[:4]:
            print(f"    from {o}")
        if len(p.origins) > 4:
            print(f"    from ... {len(p.origins) - 4} more")

    if broken:
        print("\n== Pipelines that read what the earlier stage does not write")
        for p, issues, run in sorted(broken, key=lambda t: t[0].title().lower()):
            show(p, issues, run)
    if gated:
        print("\n== The same, but built only behind a legacy switch the game never sets (not counted)")
        for why in dict.fromkeys(p.gate for p, _, _ in gated):
            print(f"  {why}")
            for p, issues, run in sorted((g for g in gated if g[0].gate == why), key=lambda t: t[0].title().lower()):
                codes = sorted({i[2] for i in issues})
                print(f"    {p.title()}  ({', '.join(codes)}; {p.origins[0]})")
    if warned and not args.no_warnings:
        print("\n== Warnings (the pipeline links, but the data is reinterpreted)")
        for p, issues, run in sorted(warned, key=lambda t: t[0].title().lower()):
            show(p, issues, run)
    if notes:
        print("\n== Mesh pipelines this shader model cannot build (the engine draws the vertex path)")
        for (title, why), (labels, run) in sorted(notes.items()):
            print(f"{title}\n    {why}\n    in {compress_labels(labels, run)}")
    if compile_fail:
        print("\n== Shaders that do not compile in a permutation (no linkage verdict for those)")
        for (title, prob), (labels, run) in sorted(compile_fail.items()):
            print(f"{title}\n    {prob}\n    in {compress_labels(labels, run)}")
    if missing_literal:
        print("\n== Named in the source, but no such shader file (linked with stub_default in its place, as the engine does)")
        for title, files in sorted(missing_literal.items()):
            print(f"{title}: missing {', '.join(sorted(files))}")
    if missing_dynamic and args.verbose:
        print("\n== Put-together names with no file (combinations the content never produces)")
        for title, files in sorted(missing_dynamic.items()):
            print(f"{title}: missing {', '.join(sorted(files))}")
    if unresolved:
        print("\n== Call sites whose names could not be resolved")
        for u in unresolved:
            print(f"    {u}")
    print(f"\n{len(selected)} pipeline(s), {len(broken)} that do not link ({errors} problem(s)), "
          f"{len(gated)} behind a legacy switch, {len(warned)} with warnings, "
          f"{len(unresolved)} unresolved call site(s)")
    return 1 if broken else 0


if __name__ == "__main__":
    sys.exit(main())
