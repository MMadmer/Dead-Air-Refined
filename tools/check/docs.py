"""What the documents say of the repository is true.

    python tools/check/docs.py

Every tracked text is read. Exit code 1 when one of these does not hold:
  paths      a path of the repository in a document's code exists, a <placeholder> standing for anything; so does a document
             named in the source, the game's data or another document (docs/dead-air/SNOW.md, SNOW.md)
  links      every document under docs is reached by links from README.md
  names      the console commands and the abilities the contracts name are in the source
  code       the source files, the Scoped::names, the CamelCase names and the calls() in a document's code are in the repository
  versions   DEPENDENCIES.md names the revision each submodule is pinned to
"""
import fnmatch
import pathlib
import re
import subprocess
import sys

REPO = pathlib.Path(__file__).resolve().parents[2]
ROOTS = ("src", "docs", "tools", "cmake", "packaging", "res", "sdk", "addons", "Externals", ".github")
TEXT = {".md", ".cpp", ".h", ".hpp", ".c", ".inl", ".cmake", ".txt", ".py", ".ps1", ".lua", ".script", ".ltx", ".ltxp", ".xml",
        ".hlsl", ".hlsli", ".ps", ".vs", ".gs", ".cs", ".s", ".json", ".yml", ".iss", ".go", ".rc", ".bat", ".manifest"}
# The contracts: what a module, a script or a player's settings may rely on.
CONTRACTS = ("MODDING.md", "XMS_ARCHITECTURE.md", "MOD_UPDATES.md", "MOD_CATALOG.md", "SAVE_COMPATIBILITY.md", "SAVE_SCRIPTS.md",
             "NQ_RUNTIME.md", "CONTENT_BUNDLES.md")
# Files of the authoring tool's repository, of the catalog's and of a vendor's SDK, which documents here point to.
ELSEWHERE = {"docs/NQ_ARCHITECTURE.md", "NQ_ARCHITECTURE.md", "NQ_FORMAT.md", "PDA_FORMAT.md", "SCENE.md", "naming-guidelines.md",
             "tools/catalog.py", "tools/qa/test_mod_catalog.py", "tools/qa/test_mod_publish.py"}
OTHERS = ("Externals/", "tools/catalog/template/")
SOURCE = (".cpp", ".c", ".h", ".hpp", ".inl", ".py", ".ps1", ".go")
CAMEL = re.compile(r"[A-Z]+[a-z0-9]+(?:[A-Z][A-Za-z0-9]*)+|[a-z]+(?:[A-Z][a-z0-9]+)+")
# The types before the names of a record's fields: such a name tells the bytes of a file and is nobody's in the code.
FIELD = re.compile(r"[usf](?:8|16|32|64)|stringZ")
# Documents that tell of other programs, or of what was found, compared and decided once: what they name need not be here.
TALES = tuple(f"docs/dead-air/{name}" for name in (
    "history/", "ANIMATION_STUDY.md", "DEPENDENCIES.md", "INTERFACE_PLAN.md", "LIFE_SIMULATION_PLAN.md",
    "OPTIMIZATION_PLAN.md", "TEST_RECORD.md", "UPSTREAM.md", "VEGETATION_GOT.md",
    "vulkan-native/DOOM_STUDY.md", "vulkan-native/IMAGES.md", "vulkan-native/MATH.md", "vulkan-native/PERF_DESIGN.md",
    "vulkan-native/SHADERS.md"))
# Names of the system, of vendors, of other engines and of the original game's scripts, the quantities of a formula, and what a
# build is given and the repository does not keep.
FOREIGN = {"LongPathsEnabled", "OMSetRenderTargets", "RelaxedPrecision", "ComputeF0", "EnvBRDF", "CGeneralTask",
           "d3d*.h", "dxgi*.h", "nvapi*.h", "dstorage*.h", "wincodec.h", "amd_ags.h", "dxcapi.h", "lj_obj.h", "spm.py", "matrix.c",
           "DepressionF", "T_mean", "a_CDOM", "farDof", "BugReportSecrets.local.h"}
# What the architecture orders and no commit has made yet. A line leaves this list with the commit that makes the file.
ORDERED = set()
COMMAND = re.compile(r"(?:r|r[1-5]|rs|g|snd|al|cl|vid|dar|ai|hud|cam|ph|mt|lua|xms|qa|wpn|ui|input|pad)_\w+")


def git(*args):
    return subprocess.run(["git", "-c", "core.quotepath=off", "-C", str(REPO), *args], capture_output=True, encoding="utf-8").stdout


def expand(text):
    """a/{b,c}.h -> a/b.h, a/c.h"""
    m = re.search(r"\{([^{}]*,[^{}]*)\}", text)
    if not m:
        return [text]
    return [whole for part in m.group(1).split(",") for whole in expand(text[:m.start()] + part.strip() + text[m.end():])]


class Tree:
    def __init__(self):
        self.files = [line for line in git("ls-files", "--cached", "--others", "--exclude-standard").splitlines() if (REPO / line).is_file()]
        self.modules = {path: commit for commit, path in re.findall(r"^160000 (\w+) 0\t(.+)$", git("ls-files", "--stage"), re.M)}
        self.known = {f.lower() for f in self.files} | {p.lower() for p in self.modules}
        for path in list(self.known):
            while "/" in path:
                path = path.rsplit("/", 1)[0]
                self.known.add(path)
        self.documents = [f for f in self.files if f.endswith(".md")]
        self.names = {f.rsplit("/", 1)[-1].lower() for f in self.documents}

    def has(self, path):
        path = path.lower()
        if path in self.known or any(path.startswith(m.lower() + "/") for m in self.modules):
            return True
        if any(c in path for c in "*?["):
            return any(fnmatch.fnmatchcase(k, path) for k in self.known)
        return False

    def ignored(self, paths):
        """What a person keeps for himself or a build makes is ignored, not tracked."""
        # A folder that is not there yet is told by what would lie in it.
        asked = "\0".join(f"{path}\0{path}/file" for path in paths)
        said = subprocess.run(["git", "-C", str(REPO), "check-ignore", "-z", "--stdin"], input=asked, capture_output=True,
                              encoding="utf-8").stdout
        return {path.removesuffix("/file") for path in said.split("\0")}

    def text(self, path):
        data = (REPO / path).read_bytes()
        try:
            return data.decode("utf-8")
        except UnicodeDecodeError:
            return data.decode("cp1251", "replace")


def quoted(text):
    """(line, what stands in code or in a link) of a document, its code blocks word by word"""
    block = False
    for number, line in enumerate(text.splitlines(), 1):
        if line.lstrip().startswith("```"):
            block = not block
        elif block:
            yield from ((number, word.strip("\"'(),;")) for word in line.split())
        else:
            for code in re.findall(r"`([^`]+)`", line):
                yield from ((number, word.strip("\"'(),;")) for word in ([code] if "<" in code else code.split()))


def paths_of(word):
    word = re.sub(r"<[^<>]*>", "*", word.replace("\\", "/"))
    word = re.sub(r"^\./", "", word)
    word = re.sub(r"(?::\d[\d,:-]*|#.*)$", "", word).rstrip("./")
    if word.split("/", 1)[0] in ROOTS and "/" in word and not re.search(r"[\s|$%=]|\.\.\.", word):
        yield from expand(word)


def names_of(line):
    """(a source file, nothing) or (nothing, a name) for every one in the code of a document's line"""
    for code in re.findall(r"`([^`]+)`", line):
        before = ""
        for word in code.replace("\\", "/").split():
            field, before = FIELD.fullmatch(before), word
            name, call, _ = word.strip("\"',;").lstrip("(").partition("(")
            name = re.sub(r":\d[\d,:-]*$", "", name.rstrip(")"))
            sources = [file for file in (path.rsplit("/", 1)[-1] for path in expand(name)) if file.endswith(SOURCE)]
            if sources:
                yield from ((file, "") for file in sources if not file.startswith("."))
            elif (re.fullmatch(r"~?\w+(?:(?:::|->)~?\w+)+", name) or CAMEL.fullmatch(name) and not field or
                    call and re.fullmatch(r"[A-Za-z_]\w+", name)):
                yield "", name


def main():
    tree, wrong = Tree(), []

    missing = []
    for document in tree.documents:
        if not document.startswith(OTHERS):
            missing += [(path, f"{document}:{number}: no {path}") for number, word in quoted(tree.text(document))
                        for path in paths_of(word) if path not in ELSEWHERE | ORDERED and not tree.has(path)]
    ignored = tree.ignored({path for path, _ in missing})
    wrong += [line for path, line in missing if path not in ignored]
    wrong += [f"tools/check/docs.py: {path} is made: it leaves ORDERED" for path in sorted(ORDERED) if tree.has(path)]

    # A tool may name its own output or the notes its data came from; whoever reads the source or the game's data looks for a document.
    named = re.compile(r"(?<![\w./\\<>-])((?:[\w.-]+[\\/])*)([\w-]+\.md)\b")
    for file in tree.files:
        if pathlib.PurePosixPath(file).suffix.lower() not in TEXT or file.startswith(OTHERS) or file == "tools/check/docs.py":
            continue
        for number, line in enumerate(tree.text(file).splitlines(), 1):
            for folder, name in named.findall(line) if ".md" in line else ():
                folder = folder.replace("\\", "/")
                if name in ELSEWHERE or "://" in line and f"{folder}{name}" in line.split("://", 1)[1]:
                    continue
                whole = folder.startswith("docs/")
                if whole and not tree.has(folder + name) or not whole and not file.startswith("tools/") and name.lower() not in tree.names:
                    wrong.append(f"{file}:{number}: no document {folder}{name}")

    reached, queue = set(), ["README.md"]
    while queue:
        document = queue.pop()
        if document in reached:
            continue
        reached.add(document)
        base = (REPO / document).parent
        for target in re.findall(r"\]\(([^)#\s]+\.md)(?:#[^)]*)?\)", tree.text(document)):
            if "://" not in target:
                path = (base / target).resolve()
                if path.is_file():
                    queue.append(path.relative_to(REPO).as_posix())
                else:
                    wrong.append(f"{document}: a link to {target}, which is not there")
    wrong += [f"{d}: no link leads to it from README.md" for d in tree.documents if d.startswith("docs/") and d not in reached]

    source = "\n".join(tree.text(f) for f in tree.files
                       if f.startswith(("src/", "packaging/", "res/")) and pathlib.PurePosixPath(f).suffix.lower() in TEXT - {".md"})
    words = set(re.findall(r"[\w-]+", source))
    for document in (f"docs/dead-air/{name}" for name in CONTRACTS):
        for number, line in enumerate(tree.text(document).splitlines(), 1):
            for code in re.findall(r"`([^`]+)`", line):
                name = code.split()[0] if code.split() else ""
                command = COMMAND.fullmatch(name)
                ability = re.fullmatch(r"[a-z]+(?:-[a-z0-9]+)+", code) and re.search(r"\babilit", line)
                if (command or ability) and name not in words:
                    wrong.append(f"{document}:{number}: nothing in the source is called {name}")

    files = {path.rsplit("/", 1)[-1] for path in ELSEWHERE} | {f.rsplit("/", 1)[-1] for f in tree.files}
    words = {word for f in tree.files if pathlib.PurePosixPath(f).suffix.lower() in TEXT - {".md"} and f != "tools/check/docs.py"
             for word in re.findall(r"\w+", tree.text(f))}
    for document in (d for d in tree.documents if not d.startswith(OTHERS + TALES)):
        block = False
        for number, line in enumerate(tree.text(document).splitlines(), 1):
            if line.lstrip().startswith("```"):
                block = not block
            for file, name in () if block else names_of(line):
                here = file in files or "*" in file and fnmatch.filter(files, file) if file else words.issuperset(re.findall(r"\w+", name))
                if not here and (file or name) not in FOREIGN:
                    wrong.append(f"{document}:{number}: nothing here is called {file or name}")

    dependencies = tree.text("docs/dead-air/DEPENDENCIES.md")
    revisions = re.findall(r"`([0-9a-f]{7,40})`", dependencies)
    wrong += [f"docs/dead-air/DEPENDENCIES.md: {path} is pinned to {commit[:10]}, which it does not name"
              for path, commit in tree.modules.items() if not any(commit.startswith(r) for r in revisions)]

    for line in wrong:
        print(line)
    print(f"{len(tree.documents)} documents, {len(tree.files)} files: {len(wrong)} wrong")
    return 1 if wrong else 0


if __name__ == "__main__":
    sys.exit(main())
