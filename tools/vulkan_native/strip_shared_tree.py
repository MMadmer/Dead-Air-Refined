"""Takes the Vulkan branches out of the shared render tree (docs/dead-air/vulkan-native/PLAN.md card F1).

  python tools/vulkan_native/strip_shared_tree.py [--dry-run]

The shared tree (xrRender, xrRender_R2, xrRenderPC_R4, xrRenderDX11) is compiled by xrRender_R4 and
xrRender_R5 only once the Vulkan module has a tree of its own. Every preprocessor condition that names XR_VULKAN
is resolved with it undefined; nothing else changes. A source that holds no code afterwards, and a header no file
includes any more, leave the disk and xrRenderPC_R4/sources.cmake. The old module directory xrRenderPC_R6 is
removed. Running it again changes nothing.
"""
import os
import posixpath
import re
import shutil
import sys

sys.path.insert(0, os.path.dirname(os.path.abspath(__file__)))
import fork_tree  # noqa: E402

REPO = fork_tree.REPO
SHARED = ["src/Layers/xrRender", "src/Layers/xrRender_R2", "src/Layers/xrRenderPC_R4", "src/Layers/xrRenderDX11"]
# Files that include headers of the shared tree: the tree itself, the two modules' own files and the engine.
INCLUDERS = ["src"]
SKIP = ("src/Layers/Vulkan/", "src/Layers/xrRenderPC_R6/")
SOURCES_CMAKE = "src/Layers/xrRenderPC_R4/sources.cmake"
OLD_MODULE = "src/Layers/xrRenderPC_R6"
EXT = (".h", ".hpp", ".inl", ".cpp", ".c")


def read(rel):
    return open(os.path.join(REPO, rel), "rb").read().decode("latin-1")


def write(rel, text):
    open(os.path.join(REPO, rel), "wb").write(text.encode("latin-1"))


def walk(roots):
    for root in roots:
        for base, dirs, names in os.walk(os.path.join(REPO, root)):
            dirs.sort()
            for name in sorted(names):
                rel = os.path.relpath(os.path.join(base, name), REPO).replace("\\", "/")
                if name.lower().endswith(EXT) and not rel.startswith(SKIP):
                    yield rel


def included_headers(texts):
    """The headers of the shared tree that any of the given files includes."""
    found = set()
    for rel, text in texts.items():
        for _, _, bracket, spelling, _ in fork_tree.includes(text):
            spelling = spelling.replace("\\", "/")
            for base in ([posixpath.dirname(rel)] if bracket == '"' else []) + [
                    "src", "src/Layers/xrRenderPC_R4", "src/Layers/xrRender_R2"]:
                cand = posixpath.normpath(posixpath.join(base, spelling))
                if os.path.isfile(os.path.join(REPO, cand)):
                    if any(cand.startswith(s + "/") for s in SHARED):
                        found.add(cand)
                    break
    return found


def main():
    cfg = fork_tree.Config({}, {"XR_VULKAN"})
    before = {rel: read(rel) for rel in walk(INCLUDERS)}
    after = dict(before)
    left, touched, changed = [], 0, []
    for rel in walk(SHARED):
        text = before[rel]
        if "XR_VULKAN" not in text:
            continue
        new, r = fork_tree.resolve_text(text, cfg, rel)
        left.extend(c for c in r.left if "XR_VULKAN" in c[2])
        touched += r.touched
        if new != text:
            after[rel] = new
            changed.append(rel)

    # Sources the strip emptied and headers it orphaned.
    emptied = sorted(rel for rel in changed if rel.endswith((".cpp", ".c"))
                     and fork_tree.has_code(before[rel]) and not fork_tree.has_code(after[rel]))
    used_before = included_headers(before)
    orphaned = set()
    while True:
        live = {k: v for k, v in after.items() if k not in emptied and k not in orphaned}
        more = (used_before - included_headers(live)) - orphaned
        if not more:
            break
        orphaned |= more
    orphaned = sorted(orphaned)
    removed = emptied + orphaned

    if "--dry-run" in sys.argv[1:]:
        print("dry run: %d files would change; would remove: %s" % (len(changed), ", ".join(removed) or "none"))
        for path, cond, names in left:
            print("left: %s: %s" % (path, cond))
        return
    for rel in changed:
        if rel not in removed:
            write(rel, after[rel])
    for rel in removed:
        os.remove(os.path.join(REPO, rel))

    cmake = read(SOURCES_CMAKE)
    lines = fork_tree.split_lines(cmake)
    gone = {posixpath.normpath(r) for r in removed}
    kept_lines = []
    for line in lines:
        m = re.search(r'"\$\{CMAKE_CURRENT_LIST_DIR\}/([^"]+)"', line)
        if m and posixpath.normpath(posixpath.join(posixpath.dirname(SOURCES_CMAKE), m.group(1))) in gone:
            continue
        kept_lines.append(line)
    if kept_lines != lines:
        write(SOURCES_CMAKE, "\n".join(kept_lines))

    old_module = os.path.join(REPO, OLD_MODULE)
    if os.path.isdir(old_module):
        shutil.rmtree(old_module)
        print("removed " + OLD_MODULE)

    print("strip: %d files changed, %d blocks resolved" % (len(changed), touched))
    print("removed (no code left): " + (", ".join(emptied) or "none"))
    print("removed (no longer included): " + (", ".join(orphaned) or "none"))
    for path, cond, names in left:
        print("left: %s: %s" % (path, cond))
    rest = [rel for rel in walk(SHARED) if "XR_VULKAN" in read(rel)]
    for rel in rest:
        for k, line in enumerate(fork_tree.split_lines(read(rel))):
            if "XR_VULKAN" in line:
                print("still named: %s:%d: %s" % (rel, k + 1, line.strip()[:100]))


if __name__ == "__main__":
    main()
