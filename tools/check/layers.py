"""The layers of the engine, held over the text of its sources (docs/dead-air/ENGINE_ARCHITECTURE.md, sections 2, 6 and 8).

  python tools/check/layers.py            what breaks a rule and is no debt, and the debts that are paid
  python tools/check/layers.py --settle   takes the paid debts out of the list
  python tools/check/layers.py --graph    who includes whom, and how much of it is debt

A module includes what stands before it in ORDER and nothing else; one of ALONE only what is named there. WORDS holds the names
that have one place in the engine. The life of the world (LIFE) has no text but what it says to the log.
What broke a rule when the check was made stands in layers_debt.txt: "<rule> <file> <header>", or "<rule> <file> <count>"
for a name. The list only shrinks: a row whose debt is paid fails the check until it is taken out, and no command adds one.

Exit code 1 when anything is told.
"""
import argparse
import collections
import fnmatch
import functools
import pathlib
import re
import subprocess
import sys

REPO = pathlib.Path(__file__).resolve().parents[2]
DEBT = "tools/check/layers_debt.txt"
CONTRACT = "docs/dead-air/ENGINE_ARCHITECTURE.md"
SOURCE = (".h", ".hpp", ".inl", ".cpp", ".c")
VULKAN = "src/Layers/Vulkan/"

# The game's own, each a folder of src/xrGame.
GAME = ["base", "alife", "object", "level", "item", "player", "creature", "place", "interface", "script", "run"]

# A module: its folders and files, the first that fits taken.
MODULES = [
    ("animation", ["src/xrCore/Animation/*", "src/Include/xrRender/Kinematic*", "src/Include/xrRender/animation_*"]),
    ("world", ["src/Common/world/*"]),
    ("weather", ["src/xrEngine/" + name for name in (
        "env/*", "Environment*", "Rain.*", "thunderbolt.*", "xr_efflensflare.*", "da_climate.*", "da_ice.*", "da_media.*", "da_season*",
        "da_snow_field.*", "VoxelTerrain*")]),
    ("xrCore", ["src/xrCore/*", "src/xrCommon/*", "src/Common/*"]),
    ("Include", ["src/Include/*"]),
    ("renderer frame", [VULKAN + name for name in ("Deferred/*", "Platform/*/da_*", "Platform/da_ffx_vk.*", "Platform/da_*_fsr_vk.cpp")]),
    ("renderer scene", [VULKAN + "Render/*"]),
    ("renderer backend", [VULKAN + "Backend/*"]),
    ("renderer device", [VULKAN + name for name in ("Core/*", "Shader/*", "Image/*", "Platform/*")]),
    ("tests", ["src/tests/*"]),
    ("tools", ["src/utils/*"]),
] + [(f"game {name}", [f"src/xrGame/{name}/*"]) for name in GAME] + [
    ("game base", ["src/xrGame/StdAfx.h", "src/xrGame/pch_script.h"]),
] + [(name, [f"src/{name}/*"]) for name in (
    "xrNet", "xrContentSync", "xrAssets", "xrLocalization", "xrMaterialSystem", "xrDevices", "xrSound", "xrScriptEngine",
    "xrXms", "xrVoxel", "xrServices", "xrCDB", "xrEffects", "xrNav", "xrCrowd", "xrLife", "xrPhoto", "xrAICore", "xrPhysics", "xrEngine", "xrUICore",
    "xrInterface", "xr_3da")]

# From the module all stand on to the ones nothing stands on.
ORDER = [
    "xrNet", "xrContentSync",                                                                  # platform: without the engine
    "xrCore", "Include", "world", "xrXms",                                                              # base and platform
    "xrAssets", "xrLocalization", "xrMaterialSystem", "xrDevices", "xrSound", "xrScriptEngine", "xrVoxel", "xrServices",  # services
    "xrCDB",                                                                                   # scene
    "animation", "xrEffects", "xrNav", "xrCrowd", "xrLife", "xrPhoto", "xrAICore", "xrPhysics",  # simulation
    "xrEngine",                                                                                # kernel
    "weather",                                                                                 # world
    "renderer device", "renderer backend", "renderer scene", "renderer frame", "xrUICore", "xrInterface",  # presentation
    *(f"game {name}" for name in GAME),
    "xr_3da", "tests", "tools",                                                                # programs
]

# What a module includes at all, where that is less than its place in ORDER allows. The life of the world is worked out from facts
# on any thread, for the game, for its tests and for a leap of time alike: it knows no object, no script and no device. The photo
# mode asks the world by photo::World. The modules of mods are read before there is an engine, and answer the kernel by FileLayers.
ALONE = {"xrXms": ("xrCore", "xrNet"), "xrLife": ("xrCore",), "xrPhoto": ("xrCore",)}

# Where a module's files look for a header beside their own folder and src, as its CMakeLists.txt says.
SEARCH = {
    "weather": ["src/xrEngine"],
    "animation": ["src/xrCore"],
    "tools": [VULKAN + "Shader"],
} | {name: [VULKAN + folder for folder in (*own, "Core", "Shader", "Image")] for name, own in (
    ("renderer device", ()), ("renderer backend", ("Backend",)), ("renderer scene", ("Render",)),
    ("renderer frame", ("Deferred", "Deferred/Base")), ("tests", ("Deferred", "Deferred/Base")))}

# Vulkan's own handles and calls: what draws the scene speaks to the device by gvk*.h. The device's handles, for the vendors'
# SDKs, are for the platform's part of the renderer.
DEVICE_CALLS = VULKAN + "Core/vk_api.h"
DEVICE_HANDLES = VULKAN + "Core/gvk_interop.h"
ABOVE_THE_BACKEND = ("renderer scene", "renderer frame")

# The code of one system, and the compiler's words. The headers beside these folders are one for every system.
MODULES_WITH_A_PLATFORM = ("xrNet", "xrCore", "xrDevices", "xrEngine", "xrInterface", "xrServices", "xrContentSync",
    "Layers/Vulkan", "xr_3da")
SYSTEMS = tuple(f"src/{module}/Platform/{system}/" for module in MODULES_WITH_A_PLATFORM for system in ("Windows", "Linux"))
PLATFORM = [folder + "*" for folder in SYSTEMS] + ["src/xrCore/Platform/*.cpp", "src/Common/Compiler.inl"]
OWN_PROGRAMS = ["src/tests/*", "src/utils/*"]


class Rule:
    """Names that have one place: `names` with * for any end or ( for a call alone, the files they are looked for in, the ones
    where they belong, the reason."""
    def __init__(self, name, names, where, but, why):
        self.name, self.where, self.but, self.why = name, where, but, why
        self.signs = [n.rstrip("*(") for n in names.split()]
        ends = {"*": r"\w*", "(": r"\b(?=\s*\()"}
        self.pattern = re.compile(r"\b(?:" + "|".join(re.escape(n.rstrip("*(")) + ends.get(n[-1], r"\b(?!\s*::)")
                                                      for n in names.split()) + ")")

    def holds(self, path):
        return any(fnmatch.fnmatchcase(path, p) for p in self.where) and not any(fnmatch.fnmatchcase(path, p) for p in self.but)

    def may_be_in(self, text):
        return any(sign in text for sign in self.signs)


LANES = "src/xrCore/Simd/Lanes.h"

# The shader compiler's interface is COM, the films are read by the system's own decoder, the narrator speaks with its voice and
# the pages of modules are drawn by its painter.
NOT_DIRECTX = [
    VULKAN + "Shader/gvk_shader_compile.cpp", "src/xrCore/Platform/Windows/Speech.cpp", "src/xrCore/Platform/Windows/VideoFile.cpp",
    "src/xrInterface/Platform/Windows/HtmlPainter.cpp"]

# Headers of the system, in small letters.
HEADERS = [
    Rule("windows", "windows.h winsock2.h ws2tcpip.h shellapi.h shlobj.h dbghelp.h psapi.h tlhelp32.h mmsystem.h objbase.h winhttp.h "
         "bcrypt.h wincrypt.h intrin.h io.h direct.h process.h share.h new.h malloc.h",
         ["src/*"], PLATFORM + OWN_PROGRAMS,
         "what the system does is asked of a platform layer (src/xrCore/Platform first)"),
    Rule("directx", "d3d* dxgi* directx* wincodec* nvapi* amd_ags* dstorage* dxcapi*", ["src/*"], NOT_DIRECTX, "DirectX, COM and NvAPI stand in the files of NOT_DIRECTX alone"),
]

# Names in the code, comments and strings apart.
WORDS = [
    Rule("directx", "ID3D* IDXGI* IWIC* D3D_* D3D9* D3D10* D3D11* D3D12* D3DX* D3DFMT_* D3DDECL* D3DVERTEXELEMENT9 D3DFORMAT D3DCOLOR "
         "D3DMATRIX DXGI_* CreateDXGIFactory* DirectX* NvAPI_* AGSContext CLSID_WIC* ComPtr __uuidof IID_* IUnknown USE_DX* USE_OGL XR_D3D* "
         "XR_VULKAN XR_NATIVE xrvk xrnative xrd3d12", ["src/*"], NOT_DIRECTX, "DirectX, COM and NvAPI stand in the files of NOT_DIRECTX alone"),
    Rule("thread", "std::thread std::jthread _beginthread _beginthreadex CreateThread",
         ["src/*"], ["src/xrCore/Threading/*", "src/xrCore/Platform/*"] + OWN_PROGRAMS,
         "work is given to TaskScheduler; a thread of one's own waits on a device or the system"),
    Rule("system-type", "DWORD HANDLE TCHAR LPTSTR LPCTSTR HMODULE HINSTANCE LARGE_INTEGER", ["src/*"], PLATFORM + OWN_PROGRAMS,
         "sizes are spelled u32 and s64, and a handle of the system stays in src/xrCore/Platform"),
    Rule("compiler", "__try __except __forceinline", ["src/*"], PLATFORM + OWN_PROGRAMS + [LANES],
         "the compiler's own words stand behind the names of src/Common/Compiler.inl"),
    Rule("result", "HRESULT S_OK S_FALSE E_FAIL E_INVALIDARG E_OUTOFMEMORY E_NOTIMPL E_POINTER", ["src/*"],
         PLATFORM + OWN_PROGRAMS + NOT_DIRECTX, "a call of the device answers gvk::Result, one of the platform layer a word of the engine"),
    Rule("result", "SUCCEEDED FAILED", [VULKAN + "*"], NOT_DIRECTX, "gvk::Succeeded and gvk::Failed ask a gvk::Result"),
    Rule("device-stage", " ".join(f"VK_PIPELINE_STAGE_2_{stage}*" for stage in (
        "ACCELERATION_STRUCTURE_COPY", "RAY_TRACING_SHADER", "MICROMAP_BUILD", "TASK_SHADER", "MESH_SHADER", "TRANSFORM_FEEDBACK",
        "CONDITIONAL_RENDERING", "COMMAND_PREPROCESS", "FRAGMENT_DENSITY_PROCESS")), [VULKAN + "*"], [],
         "a barrier names no stage of an extension the device is made without (Core/vk_device.cpp)"),
    Rule("system-call", "Sleep( SleepEx SwitchToThread GetCommandLineA GetCommandLineW VirtualProtect VirtualAlloc VirtualFree ShellExecute*",
         ["src/*"], PLATFORM + OWN_PROGRAMS,
         "a thread waits by std::this_thread or Platform/Thread.h; pages, the command line and the browser are asked of src/xrCore/Platform"),
    Rule("stack", "alloca _alloca _malloca", ["src/*"], [],
         "a list whose length is known only while the engine runs lies in a ScratchScope (src/xrCore/Memory/Scratch.h)"),
    Rule("life", "Random rand srand std::random_device std::mt19937* std::chrono* Device pSettings", ["src/xrLife/*"], [],
         "the life draws by life::Dice and tells the time by life::Time: one save lives one life on every machine"),
    Rule("life", "float double Fvector* Dvector* Fmatrix*", ["src/xrLife/*"], ["src/xrLife/Map.*", "src/xrLife/Reading.*"],
         "what lasts of the life is whole numbers: a place on the ground stands in Map.h, and Reading.h answers with one"),
    Rule("reader", "brain movement detail patrol const_cast smart_cast cast_* get_current_task can_switch_online can_switch_offline need_update "
         "specific_character get_object Random", ["src/xrGame/alife/far_reader.*"], [],
         "who shows the far ones reads the simulation by what is const, and calls nothing that chooses, finds or notes anything there"),
    Rule("reader", "lua_* luabind* LifeLua* ScriptEngine functor const_cast LifeFacts* LifeCarry* LifeTurns* StandAt",
         ["src/xrGame/alife/far_reader.*", "src/xrGame/run/life_far.*"], [],
         "who shows the far ones reads the life from LifeView: no script is asked about them, and the life is told nothing"),
]
MACHINE = re.compile(r"(?i)\b[A-Z]:[\\/]{1,2}(?:Games|Users|Work|Projects|Tools|Program Files)\b")
MACHINE_WHY = "where a thing lies on this machine is asked of tools/places.py"
SCRIPTS = (".py", ".ps1", ".psm1", ".cmake", ".txt", ".yml", ".bat", ".cmd", ".sh")

COMMENT = re.compile(r'//[^\n]*|/\*.*?\*/|"(?:\\.|[^"\\\n])*"|\'(?:\\.|[^\'\\\n])\'', re.S)
INCLUDE = re.compile(r'^[ \t]*#[ \t]*include[ \t]*(["<])([^">\n]+)[">]', re.M)


def git(*args):
    return subprocess.run(["git", "-c", "core.quotepath=off", "-C", str(REPO), *args], capture_output=True, encoding="utf-8").stdout


def text_of(path):
    return (REPO / path).read_bytes().decode("utf-8", "replace")


def code_of(text):
    """The text without comments and strings, line by line where it was; the names in an include stay."""
    def blank(m):
        inside = m.group(0)
        if inside[0] == '"' and re.search(r"#[ \t]*include[ \t]*$", text[max(0, m.start() - 20):m.start()]):
            return inside
        return "\n" * inside.count("\n") or " "
    return COMMENT.sub(blank, text)


# The life has no name of content and no text of its own in it (docs/dead-air/LIFE.md, 3): a string
# stands in a call of what speaks to the log, or of a function of the same file that does so with a text it is given. The words
# of the mechanism itself, by which data, scripts and saves call its enumerations, stand in one header; tools/check/life_names.py
# holds them and everything else apart from the names of the content.
LIFE = "src/xrLife/"
LIFE_NAMES = LIFE + "Names.h"
LIFE_SAYS = {"xr_sprintf", "Msg", "static_assert", "VERIFY", "VERIFY2", "VERIFY3", "R_ASSERT", "R_ASSERT2", "R_ASSERT3"}
# The names a table of amounts is read by (src/xrCore/Tuning.h): its section, and a key in a call of the section read.
LIFE_TABLE = re.compile(r'(Tuning::Table<[^;{}]*>\s*\w+\s*\{)\s*"engine_\w+"')
LIFE_SECTION = re.compile(r"Tuning::Section&? (\w+)")
LIFE_WHY = "a string of the life stands in a call of xr_sprintf, Msg or faults, in the reading of a table, and a name in the data"
STRING = r'"(?:\\.|[^"\\\n])*"|\'(?:\\.|[^\'\\\n])\''
BRACKET = re.compile(STRING + r"|[(){}]")
CALLED = re.compile(r"([\w.]*)\s*$")
# A function or a lambda that is given a text, up to the brace of its body.
GIVEN_A_TEXT = re.compile(r"(\w+)\s*(?:=\s*\[[^\]]*\]\s*)?\([^(){};]*\b(?:pcstr|xr_string|string_view)\b[^(){};]*\)[^(){};]*\{")


def says(call):
    return call in LIFE_SAYS or "faults" in call.split(".")


def body_of(code, start):
    """What stands from the brace at `start` to the one that closes it."""
    depth = 0
    for m in BRACKET.finditer(code, start):
        depth += {"{": 1, "}": -1}.get(m.group(0), 0)
        if not depth:
            return code[start:m.end()]
    return code[start:]


def unsaid(raw):
    """The lines of the strings of a file that nobody says to the log."""
    code = COMMENT.sub(lambda m: "\n" * m.group(0).count("\n") or " " if m.group(0)[0] == "/" else m.group(0), raw)
    code = re.sub(r"(?m)^[ \t]*#.*$", "", code)
    code = LIFE_TABLE.sub(r"\1", code)
    calling = {m.group(1): set(re.findall(r"([\w.]+)\s*\(", body_of(code, m.end() - 1))) for m in GIVEN_A_TEXT.finditer(code)}
    speakers = {name for name, called in calling.items() if any(map(says, called))}
    while more := {name for name, called in calling.items() if name not in speakers and called & speakers}:
        speakers |= more
    speakers |= {"read_time"} | {name + part for name in LIFE_SECTION.findall(code) for part in ("", ".beside", ".list", ".each")}
    calls, last = [], 0
    for m in BRACKET.finditer(code):
        sign = m.group(0)
        if sign == "(":
            calls.append(CALLED.search(code, last, m.start()).group(1))
        elif sign == "{":
            calls.append("")
        elif sign in ")}":
            del calls[-1:]
        elif sign[0] == '"' and len(sign) > 2 and not any(says(call) or call in speakers for call in calls):
            yield code.count("\n", 0, m.start()) + 1
        last = m.end()


def joined(folder, name):
    parts = folder.split("/")
    for part in name.split("/"):
        if part == "..":
            if not parts:
                return ""
            parts.pop()
        elif part != ".":
            parts.append(part)
    return "/".join(parts)


# A kernel is compiled with instructions the processor may lack (src/xrCore/Simd/Kernels.h). Of an inline function's copies
# the linker keeps one for the whole program, so a kernel includes nothing that has a function to copy.
KERNEL = ".kernels.cpp"
KERNEL_SYSTEM = {"cstddef", "cstdint", "immintrin.h"}
FUNCTION_BODY = re.compile(r"\)\s*(?:const\b\s*)?(?:noexcept\b\s*)?(?:->\s*[\w:<>*& ]+)?\{")


class Engine:
    def __init__(self):
        listed = git("ls-files", "--cached", "--others", "--exclude-standard", "--", "src", "tools", "cmake", ".github").splitlines()
        self.files = [f for f in dict.fromkeys(listed) if (REPO / f).is_file()]
        self.sources = [f for f in self.files if f.startswith("src/") and f.endswith(SOURCE)]
        self.real = {f.lower(): f for f in self.sources}
        self.leaves = {f.rsplit("/", 1)[-1].lower() for f in self.sources}
        self.wrong = []                                    # what no debt excuses
        self.told = collections.defaultdict(list)          # (rule, file, what) -> the lines that say it
        self.edges = collections.Counter()

    @functools.lru_cache(None)
    def module(self, path):
        return next((name for name, patterns in MODULES if any(fnmatch.fnmatchcase(path, p) for p in patterns)), None)

    def now(self):
        """Every fault and how often: an include once, a name as often as the file has it."""
        return {key: 1 if key[2] else len(lines) for key, lines in self.told.items()}

    def includes(self, path, module, text):
        folder = path.rsplit("/", 1)[0]
        place = ORDER.index(module)
        for m in INCLUDE.finditer(text):
            bracket, name = m.groups()
            line = text.count("\n", 0, m.start()) + 1
            if "\\" in name:
                self.wrong.append(f"{path}:{line}: \"{name}\" is written with /")
                name = name.replace("\\", "/")
            found = next((real for d in [folder, *SEARCH.get(module, ()), f"src/{path.split('/')[1]}", "src"]
                          if (real := self.real.get(joined(d, name).lower()))), None)
            if path.endswith(KERNEL) and found != LANES and name not in KERNEL_SYSTEM and (
                    not found or FUNCTION_BODY.search(code_of(text_of(found))) or [
                        n for _, n in INCLUDE.findall(text_of(found)) if n != "xrCore/Simd/Kernels.h" and n not in KERNEL_SYSTEM]):
                self.wrong.append(f"{path}:{line}: \"{name}\" may bring a function into a file of AVX-512 code (src/xrCore/Simd/Kernels.h)")
            if not found:
                for rule in HEADERS:
                    if rule.pattern.match(name.rsplit("/", 1)[-1].lower()) and rule.holds(path):
                        self.told[rule.name, path, f"<{name}>"].append((line, f"<{name}>: {rule.why}"))
                if bracket == '"' and name.rsplit("/", 1)[-1].lower() in self.leaves and "/" not in name:
                    self.wrong.append(f"{path}:{line}: \"{name}\" is in no folder this module looks through (SEARCH)")
                continue
            if not found.endswith(name.removeprefix("./").rsplit("../", 1)[-1]):
                self.wrong.append(f"{path}:{line}: \"{name}\" lies on the disk as {found}")
            if found.startswith(SYSTEMS) and not path.startswith((*SYSTEMS, "src/tests/", "src/utils/")) and not path.endswith("/stdafx.h"):
                self.wrong.append(f"{path}:{line}: \"{name}\" is for the code of one system and for a module's own precompiled header")
            if found == DEVICE_CALLS and module in ABOVE_THE_BACKEND:
                self.told["device", path, found].append((line, f"{module} includes {found}: what draws the scene speaks to the device by gvk.h"))
            if found == DEVICE_HANDLES and module in ABOVE_THE_BACKEND and not path.startswith(VULKAN + "Platform/"):
                self.told["device", path, found].append((line, f"{module} includes {found}: the device's own handles are for {VULKAN}Platform"))
            other = self.module(found)
            if other == module or not other:
                continue
            self.edges[module, other] += 1
            if other not in ALONE.get(module, ORDER):
                self.wrong.append(f"{path}:{line}: \"{name}\" is of {other}, and {module} includes {', '.join(ALONE[module])} alone (ALONE)")
            if ORDER.index(other) > place:
                self.told["layer", path, found].append((line, f"{module} includes {other} ({found}), which stands on it"))

    def read(self):
        for path in self.sources:
            module = self.module(path)
            if not module:
                self.wrong.append(f"{path}: a file of no module (MODULES)")
                continue
            raw = text_of(path)
            words = [rule for rule in WORDS if rule.may_be_in(raw) and rule.holds(path)]
            text = code_of(raw) if words or "/*" in raw else raw
            self.includes(path, module, text)
            if path.startswith(LIFE) and path.endswith(SOURCE) and path != LIFE_NAMES:
                self.wrong += [f"{path}:{number}: {LIFE_WHY}" for number in unsaid(raw)]
            for rule in words:
                for number, line in enumerate(text.split("\n"), 1):
                    for m in rule.pattern.finditer(line):
                        self.told[rule.name, path, None].append((number, f"{m.group(0)}: {rule.why}"))
        for path in self.files:
            if not path.startswith("src/") and path.endswith(SCRIPTS) and path != DEBT:
                for number, line in enumerate(text_of(path).split("\n"), 1):
                    if m := MACHINE.search(line):
                        self.told["machine-path", path, None].append((number, f"{m.group(0)}: {MACHINE_WHY}"))


def debts():
    """key -> how many times it is owed; the head of the file, which is kept"""
    head, owed = [], {}
    if (REPO / DEBT).is_file():
        for line in (REPO / DEBT).read_text("utf-8").splitlines():
            if not line or line.startswith("#"):
                head.append(line)
                continue
            rule, path, what = line.split(" ", 2)
            owed[(rule, path, None) if what.isdigit() else (rule, path, what)] = int(what) if what.isdigit() else 1
    return head, owed


def write(head, owed):
    rows = [f"{rule} {path} {what or owed[rule, path, what]}" for rule, path, what in sorted(owed, key=lambda key: (key[0], key[1], key[2] or ""))]
    with open(REPO / DEBT, "w", encoding="utf-8", newline="\n") as file:
        file.write("\n".join([*head, *rows]) + "\n")


def main():
    parser = argparse.ArgumentParser(description=__doc__, formatter_class=argparse.RawDescriptionHelpFormatter)
    parser.add_argument("--settle", action="store_true")
    parser.add_argument("--graph", action="store_true")
    options = parser.parse_args()

    engine = Engine()
    engine.read()
    head, owed = debts()
    if options.graph:
        late = collections.Counter((engine.module(path), engine.module(what)) for rule, path, what in engine.told if rule == "layer")
        for module in ORDER:
            row = [(other, n) for (one, other), n in engine.edges.items() if one == module]
            print(f"{module}: " + ", ".join(f"{other} {n}" + (f" ({late[module, other]} owed)" if late[module, other] else "")
                                            for other, n in sorted(row, key=lambda pair: ORDER.index(pair[0]))))
        return 0

    now = engine.now()
    wrong = list(engine.wrong)
    for key, lines in sorted(engine.told.items(), key=lambda item: (item[0][1], item[1][0][0])):
        if now[key] > owed.get(key, 0):
            more = f" ({now[key]} of them, {owed[key]} owed)" if key in owed else ""
            wrong += [f"{key[1]}:{line}: {said}{more}" for line, said in lines[:3 if key in owed else None]]
    paid = [key for key in owed if now.get(key, 0) < owed[key]]
    if options.settle:
        kept = {key: min(n, now.get(key, 0)) for key, n in owed.items() if now.get(key, 0)}
        write(head, kept)
        print(f"{len(paid)} debts are paid, {len(kept)} are left")
    else:
        wrong += [f"{DEBT}: {rule} {path} {what or ''} is paid: python tools/check/layers.py --settle" for rule, path, what in paid]
    if wrong:
        print("\n".join(wrong))
        print(f"{len(wrong)} faults ({CONTRACT}, sections 2, 6 and 8)")
        return 1
    print(f"{len(engine.sources)} files keep to the layers; owed: " + ", ".join(
        f"{rule} {n}" for rule, n in sorted(collections.Counter(rule for rule, _, _ in owed).items())))
    return 0


if __name__ == "__main__":
    sys.exit(main())
