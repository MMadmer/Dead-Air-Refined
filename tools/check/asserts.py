# Copyright (c) 2026 Grizzly
# Released under the MIT licence, see License.txt
"""What a debug build asks changes nothing: VERIFY and its relatives are empty in a release, their arguments with them, so what
stands inside one looks and compares and does no more. Read from the text of src.

  python tools/check/asserts.py       the assertions that do something, and what this rule makes of its own cases; exit code 1
                                      when anything is told

An assertion does something when it
  - assigns or counts: =, +=, ++ and the like, but for the capture of a lambda and a variable the assertion makes for itself;
  - calls what changes by its name: a word of CHANGES in it, unless a word of ASKS stands before that one or LOOKS names it;
  - hands a variable to a function every declaration of which takes it there as a reference or a pointer to change.
A call on a value made on the spot, Fvector().setHP(yaw, pitch), changes nothing anybody sees.
"""
import collections
import re
import sys

import layers

CHANGES = set("""acquire activate add advance allocate append apply assign attach clear close commit compress connect consume
create deactivate decompress decrease decrement delete destroy detach disable disconnect draw emplace enable enqueue enter erase
exchange exec execute fetch flush free generate increase increment init initialise initialize insert install join leave load lock
modify move notify open parse play pop post prepare push read rebuild receive register release reload remove rename render reserve
reset resize restore resume retrieve run save schedule seek send set setup shrink shutdown spawn step stop store submit swap
switch take terminate toggle try unload unlock unmap unregister update wait write""".split())
ASKS = set("already can cast check dbg debug find get had has is need should valid was".split())
# Names of what only asks, though a word of theirs is one of CHANGES.
LOOKS = set("""client_spawn_manager registered_object_to_destroy RenderActiveItemUIQuery setup_data setup_pred spawn_ini
StopAtEnd""".split())

# What another lane's branch mends: the file and what is told of it. A row goes when that work is merged.
OWED = {("src/xrUICore/XML/UITextureMaster.cpp", "lets FindItem change info")}

WORD = re.compile(r"[A-Z]+(?![a-z])|[A-Z]?[a-z]+")
ALIAS = re.compile(r"^[ \t]*#[ \t]*define[ \t]+(\w+)[ \t]+VERIFY\w*[ \t]*$", re.M)
CALL = re.compile(r"([\w)\]]\s*(?:\.|->)\s*)?\b([A-Za-z_]\w*)\s*(?:<[^()<>;]*>)?\s*\(")
ASSIGNS = re.compile(r"\+\+|--|<<=|>>=|(?<![=!<>])=(?!=)")
CAPTURE = re.compile(r"\[[&=\w\s,*]*\](?=\s*[({])")
OWN = re.compile(r"[\w>*&]\s+[*&]*\w+\s*$")
VARIABLE = re.compile(r"&?\s*(?!this\b|nullptr\b|true\b|false\b)[A-Za-z_][\w.\[\]]*(?:->[\w.\[\]]+)*")
TO_CHANGE = re.compile(r"(?!.*\bconst\b)[\w:<>,\s*]+[&*]\s*\w*\s*(?:=.*)?", re.S)
NO_TYPE = re.compile(r"\b(?:return|else|case|throw|new|delete|and|or|not|co_return|co_await)$")
OPEN, CLOSE = "([{", ")]}"


def inside(text, start):
    """What stands between the bracket before `start` and the one that closes it."""
    depth, i = 1, start
    while depth and i < len(text):
        depth += (text[i] in OPEN) - (text[i] in CLOSE)
        i += 1
    return text[start:i - 1]


def parts(text, angles=False):
    """The arguments of a call, or with `angles` the parameters of a declaration."""
    out, depth, start = [], 0, 0
    for i, c in enumerate(text):
        depth += (c in OPEN or angles and c == "<") - (c in CLOSE or angles and c == ">")
        if c == "," and not depth:
            out.append(text[start:i])
            start = i + 1
    return [part.strip() for part in (*out, text[start:]) if part.strip()]


def assertions(text):
    """The line and the inside of every assertion of a text without comments and strings."""
    names = "|".join(["VERIFY\\w*", *map(re.escape, ALIAS.findall(text))])
    for m in re.finditer(rf"\b(?:{names})\s*\(", text):
        if not text[text.rfind("\n", 0, m.start()) + 1:m.start()].lstrip().startswith("#"):
            yield text.count("\n", 0, m.start()) + 1, inside(text, m.end())


def calls(said):
    """The name and the arguments of every call; one on a value made on the spot is left out."""
    for m in CALL.finditer(said):
        if not (m[1] and re.search(r"\b[A-Z]\w*\s*\([^()]*\)\s*\.\s*$", said[:m.end(1)])):
            yield m[2], parts(inside(said, m.end()))


def changes(name, given):
    if name in LOOKS or name == "load" and all(argument.startswith("std::memory_order") for argument in given):
        return False
    words = [word.lower() for word in WORD.findall(name)]
    first = next((i for i, word in enumerate(words) if word in CHANGES), None)
    return first is not None and not ASKS & set(words[:first])


def declarations(texts, names):
    """The parameters of everything declared under one of the names, wherever it stands."""
    found = collections.defaultdict(list)
    pattern = re.compile(r"[\w>*&](?:\s+|(?<=[*&]))(?:\w+(?:<[^<>]*>)?\s*::\s*)*(" + "|".join(map(re.escape, sorted(names))) + r")\s*\(")
    for text in texts:
        for m in pattern.finditer(text):
            if not NO_TYPE.search(text[max(0, m.start() - 12):m.start() + 1]):
                found[m[1]].append(parts(inside(text, m.end()), angles=True))
    return found


def faults(said, declared):
    """What an assertion does, in words."""
    plain = CAPTURE.sub("", said)
    if any(not OWN.search(plain[:m.start()]) or m[0] != "=" for m in ASSIGNS.finditer(plain)):
        yield "assigns"
    for name, given in calls(said):
        if changes(name, given):
            yield f"calls {name}"
            continue
        fits = [d for d in declared.get(name, ()) if sum("=" not in p for p in d) <= len(given) <= len(d)]
        for i, argument in enumerate(given):
            if fits and VARIABLE.fullmatch(argument) and all(
                    TO_CHANGE.fullmatch(d[i]) and ("&" in d[i]) != argument.startswith("&") for d in fits):
                yield f"lets {name} change {argument.lstrip('& ')}"


# What the rule is held to: a piece of a source, and whether an assertion in it does something.
CASES = [
    ("VERIFY(lzo_init() == LZO_E_OK);", True),
    ("VERIFY(count = 1);", True),
    ("VERIFY2(++count < size, text);", True),
    ("VERIFY((left -= 1) >= 0);", True),
    ("VERIFY(map.insert(key).second);", True),
    ("VERIFY(file && file->Open(name));", True),
    ("VERIFY(SetTimer(a));", True),
    ("VERIFY2(true, take_name());", True),
    ("VERIFY(\n    items.erase(id)\n);", True),
    ("bool find_item(Name name, Item& found); VERIFY(find_item(name, item));", True),
    ("bool Items::find_item(Name name, Item* found) {} VERIFY(find_item(name, &item));", True),
    ("#define STEER_ASSERT VERIFY\nSTEER_ASSERT(list.pop());", True),
    ("VERIFY(count == 1 && size <= 2 && size >= 1 && size != 3);", False),
    ("VERIFY(items.end() == std::find_if(items.begin(), items.end(), [=](Item* i) { return i->id == id; }));", False),
    ("VERIFY(is_open() && !has_update() && IsLoaded() && get_add_on());", False),
    ("VERIFY(_valid(Fvector().setHP(yaw, pitch)));", False),
    ("VERIFY(owner.load(std::memory_order_relaxed) == self);", False),
    ("bool find_item(Name name, const Item& found); VERIFY(find_item(name, item));", False),
    ("bool holds(Item& item); bool holds(const Name& name); VERIFY(holds(name));", False),
    ("bool holds(Item* item); VERIFY(holds(item));", False),
    ("VERIFY2(size, \"a = b, remove()\"); // VERIFY(remove());", False),
    ("#define VERIFY(expr) do {} while (false)", False),
    ("R_ASSERT(file.open(name));", False),
]


def told(text, declared=None):
    code = layers.code_of(text)
    found = [(line, said) for line, said in assertions(code)]
    if declared is None:
        declared = declarations([code], {name for _, said in found for name, _ in calls(said)})
    return [(line, fault) for line, said in found for fault in faults(said, declared)]


def main():
    wrong = [f"tools/check/asserts.py: {'not told' if does else 'told'}: {text!r}" for text, does in CASES if bool(told(text)) != does]

    texts = {path: layers.code_of(layers.text_of(path)) for path in layers.Engine().sources}
    found = {path: list(assertions(text)) for path, text in texts.items() if "VERIFY" in text}
    names = {name for said in found.values() for _, inner in said for name, _ in calls(inner)}
    declared = declarations(texts.values(), names)
    does = [(path, line, fault) for path, said in found.items() for line, inner in said for fault in faults(inner, declared)]
    wrong += [f"{path}:{line}: the assertion {fault}, and a release leaves it out" for path, line, fault in does if (path, fault) not in OWED]
    wrong += [f"tools/check/asserts.py: OWED names {path}, which is mended" for path, fault in OWED if (path, fault) not in {(p, f) for p, _, f in does}]
    wrong += [f"tools/check/asserts.py: LOOKS names {name}, which no assertion calls" for name in sorted(LOOKS - names)]
    if wrong:
        print("\n".join(wrong))
        print(f"{len(wrong)} faults")
        return 1
    print(f"{sum(map(len, found.values()))} assertions ask and do nothing else")
    return 0


if __name__ == "__main__":
    sys.exit(main())
