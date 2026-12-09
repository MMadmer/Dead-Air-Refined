"""Historical: the tree was forked once (card F1) and has been the project's own since; task A1 stage 4 renamed its
files (tools/vulkan_native/file_names.txt), so a run of this script no longer matches it. Kept as the record of the fork.

Forks the sources of the Vulkan renderer module into a tree of its own
(docs/dead-air/vulkan-native/ARCHITECTURE.md section 4, PLAN.md card F1).

  python tools/vulkan_native/fork_tree.py --rev <commit> [--out src/Layers/Vulkan]

Reads, at the given commit, the files xrRenderPC_R6 compiles and every header they reach inside the five
render directories, resolves the preprocessor conditions the module decides (USE_DX11, XR_VULKAN and XR_NATIVE
defined, RENDER equal to R_R4; USE_OGL, USE_DX9, USE_DX10, XR_D3D12 and XR_D3D11 undefined), moves the files
to the new directories (xrRender -> Render, xrRender_R2 -> Deferred/Base, xrRenderPC_R4 -> Deferred,
xrRenderDX11 -> Backend, xrRenderPC_R6 -> Module), rewrites every include that names a moved file, applies
the patches of tools/vulkan_native/fork_fixups and writes sources.cmake. A file is written only when its
content changes; what the script wrote is listed in tools/vulkan_native/fork_manifest.txt and nothing else
under the output directory is ever touched. Prints the conditions it left and why.

The preprocessor evaluator is shared with strip_shared_tree.py.
"""
import argparse
import os
import posixpath
import re
import subprocess

REPO = os.path.normpath(os.path.join(os.path.dirname(os.path.abspath(__file__)), "..", ".."))
TOOLS = os.path.dirname(os.path.abspath(__file__))
MANIFEST = os.path.join(TOOLS, "fork_manifest.txt")
FIXUPS = os.path.join(TOOLS, "fork_fixups")

LAYERS = "src/Layers"
MAPPING = [
    ("src/Layers/xrRender_R2", "Deferred/Base"),
    ("src/Layers/xrRenderPC_R4", "Deferred"),
    ("src/Layers/xrRenderPC_R6", "Module"),
    ("src/Layers/xrRenderDX11", "Backend"),
    ("src/Layers/xrRender", "Render"),
]
# The include directories of xrRenderPC_R6 that hold sources, in its order, and their places in the fork.
ORIGINAL_DIRS = ["src/Layers/xrRenderPC_R6", "src/Layers/xrRenderPC_R4", "src", "src/Layers/xrRender_R2"]
# Paths under the output directory that other tasks own.
FOREIGN = ("Shader/", "Image/", "Core/gvk_simd.h")

FORK_DEFINED = {"USE_DX11": 1, "XR_VULKAN": 1, "XR_NATIVE": 1, "RENDER": 4,
                "R_GL": 0, "R_R1": 1, "R_R2": 2, "R_R3": 3, "R_R4": 4}
FORK_UNDEFINED = {"USE_OGL", "USE_DX9", "USE_DX10", "XR_D3D12", "XR_D3D11"}


# ---- text scanning ------------------------------------------------------------------------------------------

def split_lines(text):
    # Only "\n" ends a line: the sources are read as Latin-1, where str.splitlines would also split on bytes
    # such as 0x85 of a Windows-1251 comment.
    return text.split("\n")


def directive_lines(lines):
    """Returns the indices of the physical lines that start a preprocessor directive, with the number of
    physical lines each spans. Comments, string and character literals and raw strings are skipped."""
    starts = {}
    state = None  # None, "line", "block", "str", "chr", ("raw", delim)
    continued = False
    i = 0
    n = len(lines)
    while i < n:
        line = lines[i]
        body = line[:-1] if line.endswith("\r") else line
        if state is None and not continued and body.lstrip().startswith("#"):
            span = 1
            while body.endswith("\\") and i + span < n:
                nxt = lines[i + span]
                body = nxt[:-1] if nxt.endswith("\r") else nxt
                span += 1
            starts[i] = span
            # A directive's text still opens a block comment when it ends inside one.
            joined = "\n".join(lines[i:i + span])
            state = scan_state(joined, None)
            if state in ("line", "str", "chr"):
                state = None
            i += span
            continued = False
            continue
        state = scan_state(line, state)
        continued = body.endswith("\\") and state != "block" and not (isinstance(state, tuple))
        if state in ("line", "str", "chr") and not continued:
            state = None
        i += 1
    return starts


def scan_state(line, state):
    """Scans one physical line from the given state and returns the state at its end."""
    j = 0
    n = len(line)
    while j < n:
        c = line[j]
        if state == "block":
            k = line.find("*/", j)
            if k < 0:
                return "block"
            state = None
            j = k + 2
            continue
        if isinstance(state, tuple):
            end = ")" + state[1] + '"'
            k = line.find(end, j)
            if k < 0:
                return state
            state = None
            j = k + len(end)
            continue
        if state == "line":
            return "line"
        if state in ("str", "chr"):
            quote = '"' if state == "str" else "'"
            while j < n:
                if line[j] == "\\":
                    j += 2
                    continue
                if line[j] == quote:
                    state = None
                    j += 1
                    break
                j += 1
            continue
        if c == "/" and j + 1 < n and line[j + 1] == "/":
            return "line"
        if c == "/" and j + 1 < n and line[j + 1] == "*":
            state = "block"
            j += 2
            continue
        if c == '"':
            k = j
            while k > 0 and (line[k - 1].isalnum() or line[k - 1] == "_"):
                k -= 1
            prefix = line[k:j]
            if prefix in ("R", "u8R", "uR", "UR", "LR"):
                p = line.find("(", j + 1)
                delim = line[j + 1:p] if p >= 0 else ""
                state = ("raw", delim)
                j = p + 1 if p >= 0 else n
                continue
            state = "str"
            j += 1
            continue
        if c == "'":
            k = j
            while k > 0 and (line[k - 1].isalnum() or line[k - 1] in "_."):
                k -= 1
            if k < j and line[k].isdigit():
                j += 1  # a digit separator
                continue
            state = "chr"
            j += 1
            continue
        j += 1
    return state


def strip_comments(text):
    """Removes comments from a directive's text, keeping string literals."""
    out = []
    j = 0
    n = len(text)
    while j < n:
        c = text[j]
        if c == "/" and j + 1 < n and text[j + 1] == "/":
            break
        if c == "/" and j + 1 < n and text[j + 1] == "*":
            k = text.find("*/", j + 2)
            out.append(" ")
            j = n if k < 0 else k + 2
            continue
        if c == '"':
            k = j + 1
            while k < n and text[k] != '"':
                k += 2 if text[k] == "\\" else 1
            out.append(text[j:k + 1])
            j = k + 1
            continue
        out.append(c)
        j += 1
    return "".join(out)


def trailing_comment(text):
    """The comment at the end of a directive's text, with the spaces before it, or ""."""
    j = 0
    n = len(text)
    while j < n:
        c = text[j]
        if c == '"':
            k = j + 1
            while k < n and text[k] != '"':
                k += 2 if text[k] == "\\" else 1
            j = k + 1
            continue
        if c == "/" and j + 1 < n and text[j + 1] in "/*":
            k = j
            while k > 0 and text[k - 1] in " \t":
                k -= 1
            return text[k:]
        j += 1
    return ""


# ---- condition evaluation -------------------------------------------------------------------------------------

TOKEN = re.compile(r"\s*(?:(?P<num>0[xX][0-9a-fA-F]+|\d+)[uUlL]*|(?P<id>[A-Za-z_]\w*)|"
                   r"(?P<op>&&|\|\||==|!=|<=|>=|<<|>>|[-+*/%<>!~&|^?:(),]))")
BINARY = {"||": 1, "&&": 2, "|": 3, "^": 4, "&": 5, "==": 6, "!=": 6, "<": 7, ">": 7, "<=": 7, ">=": 7,
          "<<": 8, ">>": 8, "+": 9, "-": 9, "*": 10, "/": 10, "%": 10}


class Opaque(Exception):
    pass


class Config:
    def __init__(self, defined, undefined):
        self.defined = defined
        self.undefined = set(undefined)
        self.known = set(defined) | self.undefined


class Expr:
    """A parsed condition: a tree of (kind, start, end, ...) nodes over the comment-free text."""

    def __init__(self, text):
        self.text = text
        self.tokens = []
        pos = 0
        while pos < len(text):
            if not text[pos:].strip():
                break
            m = TOKEN.match(text, pos)
            if not m:
                raise Opaque("token")
            kind = m.lastgroup
            start = m.start(kind)
            self.tokens.append((kind, m.group(kind), start, m.end()))
            pos = m.end()
        self.i = 0
        self.root = self.ternary()
        if self.i != len(self.tokens):
            raise Opaque("trailing")

    def peek(self):
        return self.tokens[self.i] if self.i < len(self.tokens) else (None, None, len(self.text), len(self.text))

    def take(self, value=None):
        tok = self.peek()
        if tok[0] is None or (value is not None and tok[1] != value):
            raise Opaque("expected %s" % value)
        self.i += 1
        return tok

    def ternary(self):
        cond = self.binary(1)
        if self.peek()[1] == "?":
            self.take("?")
            a = self.ternary()
            self.take(":")
            b = self.ternary()
            return ("?:", cond[1], b[2], cond, a, b)
        return cond

    def binary(self, level):
        left = self.unary()
        while True:
            tok = self.peek()
            prec = BINARY.get(tok[1]) if tok[0] == "op" else None
            if prec is None or prec < level:
                return left
            self.take()
            right = self.binary(prec + 1)
            left = ("bin", left[1], right[2], tok[1], left, right)

    def unary(self):
        tok = self.peek()
        if tok[0] == "op" and tok[1] in ("!", "~", "-", "+"):
            self.take()
            child = self.unary()
            return ("un", tok[2], child[2], tok[1], child)
        if tok[0] == "op" and tok[1] == "(":
            self.take()
            inner = self.ternary()
            close = self.take(")")
            return ("paren", tok[2], close[3], inner)
        if tok[0] == "num":
            self.take()
            return ("num", tok[2], tok[3], int(tok[1].rstrip("uUlL"), 0))
        if tok[0] == "id":
            self.take()
            if tok[1] == "defined":
                if self.peek()[1] == "(":
                    self.take("(")
                    name = self.take()
                    close = self.take(")")
                    return ("defined", tok[2], close[3], name[1])
                name = self.take()
                return ("defined", tok[2], name[3], name[1])
            if self.peek()[1] == "(":
                depth = 0
                while True:
                    t = self.take()
                    if t[1] == "(":
                        depth += 1
                    elif t[1] == ")":
                        depth -= 1
                        if not depth:
                            return ("call", tok[2], t[3], tok[1])
            return ("id", tok[2], tok[3], tok[1])
        raise Opaque("primary")

    def names(self, node=None):
        node = node or self.root
        kind = node[0]
        if kind in ("id", "defined"):
            return {node[3]}
        if kind == "call":
            return {node[3]} | set(re.findall(r"[A-Za-z_]\w*", self.text[node[1]:node[2]]))
        if kind == "un":
            return self.names(node[4])
        if kind == "paren":
            return self.names(node[3])
        if kind == "bin":
            return self.names(node[4]) | self.names(node[5])
        if kind == "?:":
            return self.names(node[3]) | self.names(node[4]) | self.names(node[5])
        return set()

    def span(self, node):
        return self.text[node[1]:node[2]]

    def eval(self, cfg, node=None):
        """Returns (value or None, text); text is the condition with what is decided taken out."""
        node = node or self.root
        kind = node[0]
        if kind == "num":
            return node[3], self.span(node)
        if kind == "id":
            name = node[3]
            if name in cfg.defined:
                return cfg.defined[name], name
            if name in cfg.undefined:
                return 0, name
            return None, name
        if kind == "defined":
            name = node[3]
            if name in cfg.defined:
                return 1, self.span(node)
            if name in cfg.undefined:
                return 0, self.span(node)
            return None, self.span(node)
        if kind == "call":
            return None, self.span(node)
        if kind == "paren":
            v, t = self.eval(cfg, node[3])
            return v, (self.span(node) if t == self.span(node[3]) else "(" + t + ")")
        if kind == "un":
            v, t = self.eval(cfg, node[4])
            op = node[3]
            if v is not None:
                return {"!": int(not v), "~": ~v, "-": -v, "+": v}[op], ""
            return None, (self.span(node) if t == self.span(node[4]) else op + t)
        if kind == "?:":
            c, ct = self.eval(cfg, node[3])
            a, at = self.eval(cfg, node[4])
            b, bt = self.eval(cfg, node[5])
            if c is not None:
                return (a, at) if c else (b, bt)
            if (ct, at, bt) == (self.span(node[3]), self.span(node[4]), self.span(node[5])):
                return None, self.span(node)
            return None, "%s ? %s : %s" % (ct, at, bt)
        op = node[3]
        lv, lt = self.eval(cfg, node[4])
        rv, rt = self.eval(cfg, node[5])
        if op == "&&":
            if lv == 0 or rv == 0:
                return 0, ""
            if lv is not None and rv is not None:
                return 1, ""
            if lv is not None:
                return None, rt
            if rv is not None:
                return None, lt
        elif op == "||":
            if (lv is not None and lv) or (rv is not None and rv):
                return 1, ""
            if lv is not None and rv is not None:
                return 0, ""
            if lv is not None:
                return None, rt
            if rv is not None:
                return None, lt
        elif lv is not None and rv is not None:
            if op in ("/", "%") and rv == 0:
                return None, self.span(node)
            return {"|": lambda: lv | rv, "^": lambda: lv ^ rv, "&": lambda: lv & rv, "==": lambda: int(lv == rv),
                    "!=": lambda: int(lv != rv), "<": lambda: int(lv < rv), ">": lambda: int(lv > rv),
                    "<=": lambda: int(lv <= rv), ">=": lambda: int(lv >= rv), "<<": lambda: lv << rv,
                    ">>": lambda: lv >> rv, "+": lambda: lv + rv, "-": lambda: lv - rv, "*": lambda: lv * rv,
                    "/": lambda: int(lv / rv), "%": lambda: lv % rv}[op](), ""
        if lt == self.span(node[4]) and rt == self.span(node[5]):
            return None, self.span(node)
        return None, "%s %s %s" % (lt, op, rt)


def evaluate(cond, cfg):
    """Evaluates the text of an #if or #elif. Returns (value, text, names): value is True, False or None
    (undecided); text is the condition to keep when undecided; names are the macros it names. A condition
    that names none of the configured macros (#if 0, #if 1, a macro of its own) is undecided and kept as
    written."""
    clean = strip_comments(cond).strip()
    try:
        expr = Expr(clean)
    except Opaque:
        return None, clean, set(re.findall(r"[A-Za-z_]\w*", clean)) - {"defined"}
    names = expr.names()
    if not names & cfg.known:
        return None, clean, names
    value, text = expr.eval(cfg)
    if value is not None:
        return bool(value), "", names
    return None, text.strip(), names


# ---- conditional blocks -----------------------------------------------------------------------------------------

DIRECTIVE = re.compile(r"^(\s*#\s*)(\w*)(.*)$", re.S)


def parse_directive(lines, start, span):
    raw = lines[start:start + span]
    plain = [l[:-1] if l.endswith("\r") else l for l in raw]
    joined = " ".join(l[:-1] if k < span - 1 else l for k, l in enumerate(plain))
    m = DIRECTIVE.match(joined)
    return m.group(1), m.group(2), m.group(3), raw[0].endswith("\r")


class Resolver:
    """Resolves the conditions of one file under a configuration."""

    def __init__(self, cfg, path):
        self.cfg = cfg
        self.path = path
        self.left = []      # (path, condition, names)
        self.touched = 0

    def run(self, text):
        lines = split_lines(text)
        starts = directive_lines(lines)
        self.lines = lines
        self.directives = {}
        for start, span in starts.items():
            self.directives[start] = (span,) + parse_directive(lines, start, span)
        items, _ = self.parse(0, len(lines), top=True)
        out = []
        self.emit(items, out)
        return "\n".join(out)

    def parse(self, i, n, top=False):
        """Parses lines from i into a list of items until a directive that closes or continues a block."""
        items = []
        while i < n:
            d = self.directives.get(i)
            if d is None:
                items.append(("line", i))
                i += 1
                continue
            span, prefix, word, rest, cr = d
            if word in ("if", "ifdef", "ifndef"):
                block, i = self.parse_block(i)
                items.append(block)
                continue
            if word in ("elif", "elifdef", "elifndef", "else", "endif"):
                if top:
                    raise SystemExit("%s: unmatched #%s at line %d" % (self.path, word, i + 1))
                return items, i
            for k in range(span):
                items.append(("line", i + k))
            i += span
        if not top:
            raise SystemExit("%s: unterminated conditional" % self.path)
        return items, i

    def parse_block(self, i):
        groups = []
        n = len(self.lines)
        while True:
            span, prefix, word, rest, cr = self.directives[i]
            body, j = self.parse(i + span, n)
            groups.append((i, word, rest, body))
            span2, prefix2, word2, rest2, cr2 = self.directives[j]
            if word2 == "endif":
                return ("block", groups, j), j + span2
            i = j

    def condition(self, word, rest):
        if word in ("ifdef", "ifndef", "elifdef", "elifndef"):
            name = strip_comments(rest).strip()
            if name in self.cfg.defined:
                return word in ("ifdef", "elifdef"), "", {name}
            if name in self.cfg.undefined:
                return word in ("ifndef", "elifndef"), "", {name}
            return None, None, {name}
        if word == "else":
            return True, "", set()
        return evaluate(rest, self.cfg)

    def raw(self, at, out):
        span = self.directives[at][0]
        out.extend(self.lines[at:at + span])

    def rewritten(self, at, word, cond, keep_comment=True):
        span, prefix, old, rest, cr = self.directives[at]
        comment = trailing_comment(rest) if keep_comment else ""
        if comment and set(re.findall(r"\w+", comment)) & self.cfg.known:
            comment = ""
        return prefix + word + ((" " + cond) if cond else "") + comment.rstrip() + ("\r" if cr else "")

    def emit(self, items, out):
        for item in items:
            if item[0] == "line":
                out.append(self.lines[item[1]])
                continue
            _, groups, endif = item
            decided = []
            any_known = False
            for at, word, rest, body in groups:
                value, text, names = self.condition(word, rest)
                if names & self.cfg.known:
                    any_known = True
                decided.append((at, word, rest, body, value, text, names))
            if not any_known:
                # A block the configuration says nothing about stays as written; its bodies are resolved.
                for at, word, rest, body, value, text, names in decided:
                    if word == "else" and self.comment_names_known(at):
                        out.append(self.rewritten(at, "else", "", False))
                    else:
                        self.raw(at, out)
                    if word != "else":
                        self.left.append((self.path, self.directive_text(at), names))
                    self.emit(body, out)
                self.endif(endif, out)
                continue
            self.touched += 1
            kept = []
            for at, word, rest, body, value, text, names in decided:
                if value is False:
                    continue
                kept.append((at, word, rest, body, value, text, names))
                if value is True:
                    break
            if not kept:
                continue
            if kept[0][4] is True:
                self.emit(kept[0][3], out)
                continue
            for k, (at, word, rest, body, value, text, names) in enumerate(kept):
                if value is True:
                    out.append(self.rewritten(at, "else", ""))
                elif text is None:
                    # An #ifdef or #ifndef of an unknown macro.
                    if k == 0 and word in ("ifdef", "ifndef"):
                        self.raw(at, out)
                    else:
                        w = word.replace("elif", "") if k == 0 else word
                        if k == 0 and w in ("def", "ndef"):
                            w = "if" + w
                        out.append(self.rewritten(at, w, strip_comments(rest).strip()))
                    self.left.append((self.path, self.directive_text(at), names))
                else:
                    unchanged = text == strip_comments(rest).strip()
                    if k == 0:
                        if word == "if" and unchanged:
                            self.raw(at, out)
                        else:
                            out.append(self.rewritten(at, "if", text, unchanged))
                    else:
                        if word == "elif" and unchanged:
                            self.raw(at, out)
                        else:
                            out.append(self.rewritten(at, "elif", text, unchanged))
                    self.left.append((self.path, text, set(re.findall(r"[A-Za-z_]\w*", text)) - {"defined"}))
                self.emit(body, out)
            self.endif(endif, out)

    def comment_names_known(self, at):
        rest = self.directives[at][3]
        return bool(set(re.findall(r"\w+", trailing_comment(rest))) & self.cfg.known)

    def endif(self, at, out):
        if self.comment_names_known(at):
            out.append(self.rewritten(at, "endif", "", False))
        else:
            self.raw(at, out)

    def directive_text(self, at):
        span, prefix, word, rest, cr = self.directives[at]
        return ("#" + word + " " + strip_comments(rest).strip()).strip()


def resolve_text(text, cfg, path):
    r = Resolver(cfg, path)
    return r.run(text), r


def has_code(text):
    """Whether a source holds anything but comments and preprocessor directives."""
    lines = split_lines(text)
    starts = directive_lines(lines)
    skip = set()
    for s, span in starts.items():
        skip.update(range(s, s + span))
    body = "\n".join(l for k, l in enumerate(lines) if k not in skip)
    out = []
    state = None
    for line in split_lines(body):
        j = 0
        while j < len(line):
            if state == "block":
                k = line.find("*/", j)
                if k < 0:
                    j = len(line)
                    break
                state = None
                j = k + 2
                continue
            if line.startswith("//", j):
                break
            if line.startswith("/*", j):
                state = "block"
                j += 2
                continue
            out.append(line[j])
            j += 1
    return bool("".join(out).strip())


# ---- includes ----------------------------------------------------------------------------------------------------

INCLUDE = re.compile(r'^(\s*#\s*include\s*)([<"])([^>"]+)([>"])(.*)$', re.S)


def includes(text):
    """Yields (line index, prefix, bracket, spelling, rest) of every include directive."""
    lines = split_lines(text)
    for start in sorted(directive_lines(lines)):
        m = INCLUDE.match(lines[start])
        if m:
            yield start, m.group(1), m.group(2), m.group(3), m.group(5)


class Files:
    """The file names of the commit, looked up without regard to case as Windows does."""

    def __init__(self, names):
        self.by_key = {n.lower(): n for n in names}

    def get(self, path):
        return self.by_key.get(posixpath.normpath(path).lower())


def resolve_include(files, includer, bracket, spelling, dirs):
    """The repository path an include reaches from an includer, searching as the compiler does."""
    spelling = spelling.replace("\\", "/")
    if bracket == '"':
        hit = files.get(posixpath.join(posixpath.dirname(includer), spelling))
        if hit:
            return hit
    for d in dirs:
        hit = files.get(posixpath.join(d, spelling))
        if hit:
            return hit
    return None


def git(*args):
    return subprocess.run(("git",) + args, cwd=REPO, capture_output=True, check=True).stdout


def read_at(rev, path):
    return git("show", "%s:%s" % (rev, path)).decode("latin-1")


def read_many(rev, paths):
    """The concatenated texts of many files of a commit (for searching only)."""
    out = []
    batch = []
    size = 0
    for p in paths:
        batch.append("%s:%s" % (rev, p))
        size += len(p) + len(rev) + 4
        if size > 24000:
            out.append(git("show", *batch).decode("latin-1"))
            batch, size = [], 0
    if batch:
        out.append(git("show", *batch).decode("latin-1"))
    return "\n".join(out)


def mapped(path, out_rel):
    for src, dst in MAPPING:
        if path == src or path.startswith(src + "/"):
            return posixpath.join(out_rel, dst, path[len(src) + 1:])
    return None


def sources_of_module(rev, files):
    """The files xrRenderPC_R6 lists: R4's sources.cmake without xrRender_R4.cpp, and its own."""
    listed = []
    text = read_at(rev, "src/Layers/xrRenderPC_R4/sources.cmake")
    for rel in re.findall(r'"\$\{CMAKE_CURRENT_LIST_DIR\}/([^"]+)"', text):
        path = files.get(posixpath.join("src/Layers/xrRenderPC_R4", rel))
        if not path:
            raise SystemExit("sources.cmake names a missing file: " + rel)
        if not path.endswith("/xrRender_R4.cpp"):
            listed.append(path)
    own = read_at(rev, "src/Layers/xrRenderPC_R6/CMakeLists.txt")
    block = re.search(r"target_sources\(xrRenderPC_R6\s+PRIVATE(.*?)\)", own, re.S).group(1)
    for tok in block.split():
        if not tok.startswith("$"):
            listed.append(files.get("src/Layers/xrRenderPC_R6/" + tok))
    return listed


def shared_headers(rev, files, render_dirs):
    """Files of the render directories that headers outside them include: these stay shared, so a translation
    unit of the module and an engine header never reach two copies of one declaration."""
    outside = {}
    for n in files.by_key.values():
        if (n.startswith("src/") and n.lower().endswith((".h", ".hpp", ".inl"))
                and (not n.startswith("src/Layers/")
                     or n.startswith(("src/Layers/xrRenderVK/", "src/Layers/xrRenderDX12/", "src/Layers/xrAPI/")))):
            outside.setdefault(posixpath.dirname(n), []).append(n)
    found = set()
    for d in sorted(outside):
        text = read_many(rev, sorted(outside[d]))
        for spelling in re.findall(r'#\s*include\s*["<]([^">]+)[">]', text):
            hit = files.get(posixpath.join(d, spelling)) or files.get(posixpath.join("src", spelling))
            if hit and any(hit.startswith(r + "/") for r in render_dirs):
                found.add(hit)
    todo = sorted(found)
    while todo:
        path = todo.pop()
        for _, _, bracket, spelling, _ in includes(read_at(rev, path)):
            hit = resolve_include(files, path, bracket, spelling, ["src"])
            if hit and hit not in found and any(hit.startswith(d + "/") for d in render_dirs):
                found.add(hit)
                todo.append(hit)
    return found


# ---- fix-ups -----------------------------------------------------------------------------------------------------

def apply_fixups(texts, out_rel):
    """Applies the unified diffs of fork_fixups (paths relative to the output directory) to the forked texts."""
    applied = []
    if not os.path.isdir(FIXUPS):
        return applied
    for name in sorted(os.listdir(FIXUPS)):
        if not name.endswith(".patch"):
            continue
        patch = open(os.path.join(FIXUPS, name), encoding="latin-1").read().replace("\r\n", "\n")
        for target, hunks in parse_patch(patch):
            key = posixpath.join(out_rel, target)
            if key not in texts:
                raise SystemExit("fixup %s: %s is not forked" % (name, target))
            texts[key] = apply_hunks(texts[key], hunks, name, target)
        applied.append(name)
    return applied


def parse_patch(patch):
    files = []
    lines = patch.split("\n")
    i = 0
    while i < len(lines):
        if lines[i].startswith("+++ "):
            target = lines[i][4:].split("\t")[0].strip()
            target = target[2:] if target.startswith("b/") else target
            hunks = []
            i += 1
            while i < len(lines) and lines[i].startswith("@@"):
                i += 1
                old, new = [], []
                while i < len(lines) and lines[i][:1] in (" ", "-", "+") and not lines[i].startswith(("--- ", "+++ ")):
                    tag, body = lines[i][:1], lines[i][1:]
                    if tag in (" ", "-"):
                        old.append(body)
                    if tag in (" ", "+"):
                        new.append(body)
                    i += 1
                hunks.append((old, new))
            files.append((target, hunks))
            continue
        i += 1
    return files


def apply_hunks(text, hunks, name, target):
    lines = split_lines(text)
    cr = [l.endswith("\r") for l in lines]
    plain = [l[:-1] if c else l for l, c in zip(lines, cr)]
    for old, new in hunks:
        hits = [k for k in range(len(plain) - len(old) + 1) if plain[k:k + len(old)] == old]
        if len(hits) != 1:
            raise SystemExit("fixup %s: a hunk of %s matches %d places" % (name, target, len(hits)))
        k = hits[0]
        ending = cr[k] if k < len(cr) else False
        plain[k:k + len(old)] = new
        cr[k:k + len(old)] = [ending] * len(new)
    return "\n".join(l + ("\r" if c else "") for l, c in zip(plain, cr))


# ---- the fork ----------------------------------------------------------------------------------------------------

def new_spelling(files, newfiles, includer_old, includer_new, bracket, spelling, target_old, target_new,
                 new_dirs, out_rel):
    """The spelling under which the forked includer reaches the target's new place."""
    def reaches(sp):
        sp = sp.replace("\\", "/")
        if bracket == '"':
            cand = posixpath.normpath(posixpath.join(posixpath.dirname(includer_new), sp))
            if cand.lower() in newfiles or (files.get(cand) and not cand.startswith(out_rel + "/")):
                return cand.lower() == target_new.lower()
        for d in new_dirs:
            cand = posixpath.normpath(posixpath.join(d, sp))
            if cand.lower() in newfiles or (files.get(cand) and not cand.startswith(out_rel + "/")):
                return cand.lower() == target_new.lower()
        return False

    if reaches(spelling):
        return spelling
    if target_new.startswith("src/"):
        candidate = target_new[4:]
        if reaches(candidate) and (spelling.startswith("Layers/") or target_old == target_new):
            return candidate
    rel = posixpath.relpath(target_new, posixpath.dirname(includer_new))
    if bracket == '"' and reaches(rel):
        return rel
    if target_new.startswith("src/") and reaches(target_new[4:]):
        return target_new[4:]
    raise SystemExit("%s: no spelling reaches %s" % (includer_old, target_new))


def main():
    ap = argparse.ArgumentParser(description=__doc__.split("\n")[0])
    ap.add_argument("--rev", required=True)
    ap.add_argument("--out", default="src/Layers/Vulkan")
    args = ap.parse_args()
    out_rel = args.out.replace("\\", "/").strip("/")
    rev = git("rev-parse", "--verify", args.rev + "^{commit}").decode().strip()

    files = Files(git("ls-tree", "-r", "--name-only", rev).decode("utf-8").split("\n")[:-1])
    render_dirs = [src for src, _ in MAPPING]
    in_render = lambda p: any(p.startswith(d + "/") for d in render_dirs)
    shared = shared_headers(rev, files, render_dirs)
    cfg = Config(FORK_DEFINED, FORK_UNDEFINED)
    new_dirs = [mapped(d, out_rel) or d for d in ORIGINAL_DIRS]

    listed = sources_of_module(rev, files)
    # First pass: resolve the conditions and find every file the module reaches.
    resolved, reached_from = {}, {}
    left, touched = [], 0
    queue = list(listed)
    seen = set(queue)
    while queue:
        path = queue.pop(0)
        text, r = resolve_text(read_at(rev, path), cfg, path)
        resolved[path] = text
        left.extend(r.left)
        touched += r.touched
        for _, _, bracket, spelling, _ in includes(text):
            hit = resolve_include(files, path, bracket, spelling, ORIGINAL_DIRS)
            if hit and in_render(hit) and hit not in shared and hit not in seen:
                seen.add(hit)
                queue.append(hit)

    # Sources that hold nothing for this module (another interface's files) are not forked.
    empty = sorted(p for p in listed if p.endswith(".cpp") and not has_code(resolved[p]))
    forked = sorted(p for p in resolved if p not in empty)
    newname = {p: mapped(p, out_rel) for p in forked}
    newfiles = {n.lower() for n in newname.values()}

    # Second pass: rewrite the includes.
    texts = {}
    for path in forked:
        text = resolved[path]
        lines = split_lines(text)
        for at, prefix, bracket, spelling, rest in includes(text):
            hit = resolve_include(files, path, bracket, spelling, ORIGINAL_DIRS)
            if not hit:
                continue
            target_new = newname.get(hit, hit)
            sp = new_spelling(files, newfiles, path, newname[path], bracket, spelling, hit, target_new,
                              new_dirs, out_rel)
            if sp != spelling:
                close = ">" if bracket == "<" else '"'
                lines[at] = prefix + bracket + sp + close + rest
        texts[newname[path]] = "\n".join(lines)

    fixups = apply_fixups(texts, out_rel)

    # The source list of the module.
    listed_new = sorted(newname[p] for p in forked if p in listed or p.endswith(".cpp"))
    lst = ["# Generated by tools/vulkan_native/fork_tree.py from %s; do not edit." % rev[:9],
           "set(XRAY_RENDER_VK_SOURCES"]
    lst += ['    "${CMAKE_CURRENT_LIST_DIR}/%s"' % posixpath.relpath(p, out_rel) for p in listed_new]
    lst += [")", ""]
    texts[posixpath.join(out_rel, "sources.cmake")] = "\n".join(lst)

    for p in texts:
        rel = posixpath.relpath(p, out_rel)
        if rel.startswith(FOREIGN):
            raise SystemExit("refusing to write %s: another task owns it" % p)

    # Write what changed, remove what this script wrote before and no longer makes.
    old = []
    if os.path.exists(MANIFEST):
        old = [l.strip() for l in open(MANIFEST, encoding="utf-8") if l.strip() and not l.startswith("#")]
    written = 0
    for p, text in sorted(texts.items()):
        full = os.path.join(REPO, p)
        data = text.encode("latin-1")
        if os.path.exists(full) and open(full, "rb").read() == data:
            continue
        os.makedirs(os.path.dirname(full), exist_ok=True)
        open(full, "wb").write(data)
        written += 1
    removed = 0
    for p in old:
        if p not in texts and p.startswith(out_rel + "/"):
            full = os.path.join(REPO, p)
            if os.path.exists(full):
                os.remove(full)
                removed += 1
            d = os.path.dirname(full)
            while d.startswith(os.path.join(REPO, out_rel)) and os.path.isdir(d) and not os.listdir(d):
                os.rmdir(d)
                d = os.path.dirname(d)
    manifest = "# Files written by tools/vulkan_native/fork_tree.py at %s.\n" % rev + "".join(p + "\n" for p in sorted(texts))
    if not os.path.exists(MANIFEST) or open(MANIFEST, encoding="utf-8").read() != manifest:
        open(MANIFEST, "w", encoding="utf-8", newline="\n").write(manifest)

    # The report.
    per_dir = {}
    for p, text in texts.items():
        d = posixpath.dirname(posixpath.relpath(p, out_rel)) or "."
        d = "Deferred/Base" if d.startswith("Deferred/Base") else d.split("/")[0]
        n, lines = per_dir.get(d, (0, 0))
        per_dir[d] = (n + 1, lines + text.count("\n") + (0 if text.endswith("\n") else 1))
    print("fork of %s: %d files (%d sources of another interface left out), %d blocks resolved"
          % (rev[:9], len(texts), len(empty), touched))
    for d in sorted(per_dir):
        print("  %-14s %4d files %7d lines" % (d, per_dir[d][0], per_dir[d][1]))
    print("shared with the engine's headers, not forked: " + ", ".join(sorted(shared)))
    print("left out: " + ", ".join(empty))
    print("fix-ups: " + (", ".join(fixups) or "none"))
    print("written %d, removed %d" % (written, removed))
    counts = {}
    for path, cond, names in left:
        counts.setdefault(cond, [0, names])[0] += 1
    print("conditions left: %d (%d distinct)" % (len(left), len(counts)))
    for cond, (n, names) in sorted(counts.items(), key=lambda kv: (-kv[1][0], kv[0])):
        api = sorted(names & cfg.known)
        why = ("still names " + ", ".join(api)) if api else ("names " + ", ".join(sorted(names)) if names else "a constant")
        print("  %4d  %s  [%s]" % (n, cond, why))


if __name__ == "__main__":
    main()
