# Copyright (c) 2026 Grizzly
# Released under the MIT licence, see License.txt
"""A digest of the code a function runs, for the caches of the texture tools: the definitions of its module it names,
and the ones those name, followed through the local modules (tools/) it reaches by an imported name or `module.name`.
The digest reads the syntax tree, so a comment or a layout change keeps it; any change of what runs changes it."""
import ast
import hashlib
import os
import sys
import types

TOOLS = os.path.normcase(os.path.normpath(os.path.join(os.path.dirname(os.path.abspath(__file__)), '..', '..')))
_parsed = {}


def _local(mod):
    f = getattr(mod, '__file__', None)
    return isinstance(mod, types.ModuleType) and f and os.path.normcase(os.path.abspath(f)).startswith(TOOLS + os.sep)


def _module(mod):
    """A module's top-level definitions by name, and the names it imports from local modules."""
    if mod.__name__ not in _parsed:
        with open(mod.__file__, encoding='utf-8') as f:
            tree = ast.parse(f.read())
        defs, froms = {}, {}
        for node in tree.body:
            names = []
            if isinstance(node, (ast.FunctionDef, ast.AsyncFunctionDef, ast.ClassDef)):
                names = [node.name]
            elif isinstance(node, (ast.Assign, ast.AnnAssign, ast.AugAssign)):
                for t in node.targets if isinstance(node, ast.Assign) else [node.target]:
                    names += [n.id for n in ast.walk(t) if isinstance(n, ast.Name)]
            elif isinstance(node, ast.ImportFrom) and node.module:
                for a in node.names:
                    froms[a.asname or a.name] = (node.module, a.name)
            for n in names:
                defs.setdefault(n, []).append(node)
        _parsed[mod.__name__] = (defs, froms)
    return _parsed[mod.__name__]


def digest(mod, *roots, extra=()):
    """The digest of the named functions of a module, everything they reach, and the extra values."""
    seen, todo = set(), [(mod, r) for r in roots]
    while todo:
        m, name = todo.pop()
        if (m.__name__, name) in seen:
            continue
        seen.add((m.__name__, name))
        defs, froms = _module(m)
        if name in froms:
            src = sys.modules.get(froms[name][0])
            if src is not None and _local(src):
                todo.append((src, froms[name][1]))
            continue
        for node in defs.get(name, []):
            for n in ast.walk(node):
                if isinstance(n, ast.Name) and (n.id in defs or n.id in froms):
                    todo.append((m, n.id))
                elif isinstance(n, ast.Attribute) and isinstance(n.value, ast.Name):
                    sub = getattr(m, n.value.id, None)
                    if _local(sub):
                        todo.append((sub, n.attr))
    h = hashlib.sha256()
    for mname, name in sorted(seen):
        h.update(('%s.%s\0' % (mname, name)).encode('utf-8'))
        for node in _module(sys.modules[mname])[0].get(name, []):
            h.update(ast.dump(node).encode('utf-8'))
    for x in extra:
        h.update(b'\0' + repr(x).encode('utf-8'))
    return h.hexdigest()


def files(paths):
    """The digest of files by their size and time (a file that is not there is one too)."""
    h = hashlib.sha256()
    for p in sorted(set(paths)):
        try:
            st = os.stat(p)
            h.update(('%s\0%d\0%d\0' % (os.path.normcase(p), st.st_size, st.st_mtime_ns)).encode('utf-8'))
        except OSError:
            h.update(('%s\0-\0' % os.path.normcase(p)).encode('utf-8'))
    return h.hexdigest()
