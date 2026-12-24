# Copyright (c) 2026 Grizzly
# Released under the MIT licence, see License.txt
"""The macros of the renderer's shaders and the permutations a release brings compiled, read from the one list of them
(src/Layers/Vulkan/Shader/gvk_shader_options.inl): what the shader checks compile is what the renderer and the release's
pack are made of. The walk of declared() is DeclaredPermutations' of gvk_shader_options.cpp.

    python tools\\qa\\shader_options.py      # the list as the checks see it, and what is wrong with it
"""
import dataclasses
import itertools
import pathlib
import re
import sys

LIST = pathlib.Path(__file__).resolve().parents[2] / "src" / "Layers" / "Vulkan" / "Shader" / "gvk_shader_options.inl"
DECLARATION = re.compile(r"^GVK_([A-Z_]+)\((.*)\)$")
ARGUMENT = re.compile(r'"([^"]*)"|([^\s,"]+)')


@dataclasses.dataclass(frozen=True)
class Option:
    """kind: SETTING, NUMBER, SWITCH, PASS, NATIVE or DEVICE. values: the macros of each, ("A=1", "B=2")."""
    id: str
    kind: str
    values: tuple
    files: tuple = ()

    @property
    def macros(self):
        return frozenset(word.split("=")[0] for value in self.values for word in value)

    def place(self, text):
        """The place of a value a preset gives, None for one the option has not."""
        if self.kind == "NUMBER":
            return next((i for i, value in enumerate(self.values) if value[0].split("=")[1] == text), None)
        return int(text) if text.isdigit() and int(text) < len(self.values) else None


class Options:
    def __init__(self, text):
        self.constants, self.options, self.presets, self.left_out, self.faults = (), {}, {}, (), []
        for line in text.splitlines():
            found = DECLARATION.match(line)
            if not found:
                if line.startswith("GVK_"):
                    self.faults.append(f"not a declaration of one line: {line}")
                continue
            kind, args = found[1], [a or b for a, b in ARGUMENT.findall(found[2])]
            if kind == "CONSTANT":
                self.constants += (f"{args[0]}={args[1]}",)
            elif kind == "PRESET":
                self.presets[args[0]] = dict(word.split("=") for word in args[1].split())
            elif kind == "LEFT_OUT":
                self.left_out += (args[0],)
            else:
                files = tuple(args.pop(1).split()) if kind == "PASS" else ()
                macro = args.pop(1) if kind in ("NUMBER", "DEVICE") else None
                values = tuple((f"{macro}={v}",) if macro and v else tuple(v.split()) for v in args[1:])
                self.options[args[0]] = Option(args[0], kind, values, files)
        for name, picks in self.presets.items():
            for key, value in picks.items():
                option = self.options.get(key)
                if not option or option.kind not in ("SETTING", "NUMBER") or option.place(value) is None:
                    self.faults.append(f"the preset {name} gives no value of a setting with {key}={value}")

    def of(self, *kinds):
        return [option for option in self.options.values() if option.kind in kinds]

    def pick(self, preset, option):
        return option.place(self.presets[preset].get(option.id, "")) or 0

    def preset(self, name, only=None, without=()):
        """The macros a preset sets, of the settings named by `only` or of all but `without`."""
        return tuple(word for option in self.of("SETTING", "NUMBER")
                     if (only is None or option.id in only) and option.id not in without
                     for word in option.values[self.pick(name, option)])

    def declared(self, path, reads, native=False):
        """The permutations of a file a release brings: tuples of macros. reads(macro) says whether the file or one it
        includes names it."""
        if any(part in path for part in self.left_out):
            return []
        read = [option for option in self.options.values() if any(map(reads, option.macros))]
        settings = [] if native else [o for o in read if o.kind in ("SETTING", "NUMBER")]
        products = [o for o in read if o.kind == "DEVICE" or o.kind == ("NATIVE" if native else "PASS") and
                    (not o.files or path.startswith(o.files))]
        combinations = set()
        for preset in self.presets:
            picks = tuple(self.pick(preset, option) for option in settings)
            combinations.add(picks)
            for i, option in enumerate(settings):
                combinations.update(picks[:i] + (value,) + picks[i + 1:] for value in range(len(option.values)))
        return [tuple(itertools.chain(() if native else self.constants,
                                      *(o.values[v] for o, v in zip(settings, picks)), *product))
                for picks in sorted(combinations) for product in itertools.product(*(o.values for o in products))]


def load():
    options = Options(LIST.read_text("utf-8"))
    if options.faults:
        sys.exit(f"{LIST}: " + "; ".join(options.faults))
    return options


def main():
    options = load()
    print(f"{len(options.constants)} constants, {len(options.options)} options, {len(options.presets)} presets")
    for option in options.options.values():
        print(f"  {option.kind.lower():<8} {option.id:<20} " + " | ".join(" ".join(v) or "-" for v in option.values))
    for name in options.presets:
        print(f"  {name}: " + " ".join(options.preset(name)))
    return 0


if __name__ == "__main__":
    sys.exit(main())
