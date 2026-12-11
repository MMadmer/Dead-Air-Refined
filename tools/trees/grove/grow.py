# Copyright (c) 2026 Grizzly
# Released under the MIT licence, see License.txt
"""Grows the recipes' variants on every core (docs/dead-air/TREES.md, "Grown trees and the generator").

Each variant grows in grove_grow.exe (accel/grove_grow.cpp: The Grove 11's simulation ported to C++, its shade on
every core); the variants grow side by side, `--jobs` at a time (half the cores by default), and the cores are shared
out among their shade threads. The native grower reads the add-on's properties and twigs as grove_data.py dumped them
(<work>/grove/data): grow.py resolves a variant's properties the add-on's way - the properties the add operator plants
with, the recipe's preset read as the add-on reads a preset, the recipe's and the variant's properties - and hands them
over in <variant>.in. --check-props compares that resolution with the add-on's own for every variant and grows nothing.

--addon grows in headless Blender with the add-on itself (export_grove.py, its shade through grove_accel.py): the
reference the native grower is held to, and the only way to a .blend for --previews (the views render_views.py draws,
in the prev folder).

A variant is kept unless --force while its raw export was grown from the same input by the same grower: its stamp
(<variant>_raw.stamp, the input but its threads and its output, the twig's data, the grower's sources and compiler
flags) says so; a raw export without one is grown again. The grower is built again when the one in build\trees was not
built from those sources and flags (grove_grow.exe.source). A variant whose input the native grower cannot grow is
reported and the others grow. With --addon a raw export newer than its recipe and the add-on's scripts is kept, and
has no stamp. Writes <work>/grove/<species>/<variant>_raw.json, <variant>_raw.stamp and <variant>.log.

Usage: python -I grow.py [--only sp1,sp2] [--variants v1,v2] [--jobs N] [--force] [--work DIR]
       [--addon [--previews] [--blender EXE]] [--check-props]
"""
import argparse
import concurrent.futures
import hashlib
import json
import os
import struct
import subprocess
import sys
import time

HERE = os.path.dirname(os.path.abspath(__file__))
REPO = os.path.normpath(os.path.join(HERE, '..', '..', '..'))
CONTENT = os.path.normpath(os.path.join(REPO, '..', '..', 'Dead-Air-Refined_Assets'))
WORK = os.path.join(CONTENT, 'work', 'trees')
BLENDER = os.environ.get('BLENDER_PATH', r'C:\Program Files (x86)\Steam\steamapps\common\Blender\blender.exe')
TWIGS = r'D:\Programs\The Grove - Twigs'
GROWER = os.path.join(REPO, 'build', 'trees', 'grove_grow.exe')
GROWER_SOURCES = [os.path.join(HERE, 'accel', n) for n in ('grove_grow.cpp', 'grove_shade.h')]
GROWER_BUILD = os.path.join(HERE, 'accel', 'build_accel.ps1')

# What the add-on's read_preset sets when a preset does not name it.
PRESET_DEFAULTS = dict(shade_area_depth=0.0, shade_area_reduce=0.0, shade_leaf_sides=False, thicken_deadwood=0.0,
                       bend_reaction=0.0, surround_enabled=False, surround_density=0.7, surround_distance=4.0,
                       surround_height=5.0, surround_grow=True, auto_prune_enabled=True)
# The add-on's names of its own objects, which differ in every Blender session.
SESSION_NAMES = ('unique_id', 'bark_material_name')
# What the native grower does not grow: the add-on's environment reactions and surrounding trees.
UNPORTED = ('react_enabled', 'surround_enabled', 'record_enabled')


def f32(x):
    return struct.unpack('f', struct.pack('f', x))[0]


def assign(kinds, values, key, value):
    """Sets a property the way Blender's property group takes a value: False where it would refuse the value's type.
    A float property keeps single precision."""
    kind = kinds.get(key, {}).get('type')
    if kind == 'FLOAT' and isinstance(value, (int, float)):
        values[key] = f32(float(value))
    elif kind == 'INT' and isinstance(value, int):
        values[key] = int(value)
    elif kind == 'BOOLEAN' and isinstance(value, (bool, int)):
        values[key] = bool(value)
    elif kind in ('ENUM', 'STRING') and isinstance(value, str):
        values[key] = value
    else:
        return False
    return True


def read_preset(path, kinds, values):
    """The add-on's read_preset (Presets.py): a .seed file's `key = value` lines over the properties."""
    preset = {}
    with open(path) as f:
        for line in f:
            parts = line.split('=')
            if len(parts) != 2:
                continue
            key, value = parts[0].strip(), parts[1].strip()
            if key not in kinds or not value:
                continue
            if value == 'True':
                value = True
            elif value == 'False':
                value = False
            elif value[0] == value[-1] == '"':
                value = value[1:-1]
            else:
                for cast in (int, float):
                    try:
                        value = cast(value)
                        break
                    except ValueError:
                        pass
            preset[key] = value
    for key, value in preset.items():
        assign(kinds, values, key, value)
    for key, value in PRESET_DEFAULTS.items():
        if key not in preset:
            assign(kinds, values, key, value)


class Data:
    """The add-on as grove_data.py dumped it."""

    def __init__(self, work):
        self.folder = os.path.join(work, 'grove', 'data')
        self.path = os.path.join(self.folder, 'props.json')
        if not os.path.isfile(self.path):
            raise SystemExit(f'[grow] {self.path} is missing: run grove_data.py first')
        with open(self.path, encoding='utf-8') as f:
            d = json.load(f)
        self.kinds, self.added, self.resolved = d['props'], d['added'], d['resolved']
        self.presets, self.twig_files = d['presets'], d['twigs']
        self._roles = {}

    def twig(self, recipe):
        paths = [p for p in self.twig_files if recipe['twig'] in p]
        if not paths:
            raise SystemExit(f"[grow] {recipe['species']}: no twig {recipe['twig']}")
        return paths[0]

    def twig_data(self, twig):
        return os.path.join(self.folder, 'twigs', self.twig_files[twig] + '.json')

    def roles(self, twig):
        if twig not in self._roles:
            with open(self.twig_data(twig), encoding='utf-8') as f:
                self._roles[twig] = json.load(f)['roles']
        return self._roles[twig]

    def resolve(self, recipe, variant):
        """A variant's properties as the add-on holds them when export_grove.py starts to grow it."""
        values = {k: v for k, v in self.added.items() if v is not None}
        read_preset(os.path.join(self.presets, recipe['preset'] + '.seed'), self.kinds, values)
        values['presets_menu'] = values['preset_name'] = recipe['preset']
        values['twig_menu'] = self.twig(recipe)
        for key, value in list(recipe.get('params', {}).items()) + list(variant.get('params', {}).items()):
            if key not in self.kinds:
                raise SystemExit(f"[grow] {variant['name']}: unknown property {key}")
            if not assign(self.kinds, values, key, value):
                raise SystemExit(f"[grow] {variant['name']}: {key} takes no {value!r}")
        return values


def number(value):
    if isinstance(value, bool):
        return '1' if value else '0'
    if isinstance(value, (int, float)):
        return repr(value)
    if isinstance(value, str) and value.lstrip('-').isdigit():
        return value
    return None


def check_props(data, recipes):
    """The resolution compared with the add-on's own, variant by variant."""
    bad = checked = 0
    for recipe in recipes:
        for v in recipe.get('variants', []):
            theirs = data.resolved.get(v['name'])
            if theirs is None:
                print(f"[grow] {v['name']}: not in {data.path} (run grove_data.py again)")
                bad += 1
                continue
            ours = data.resolve(recipe, v)
            checked += 1
            for key, value in theirs.items():
                if key in SESSION_NAMES:
                    continue
                mine = ours.get(key)
                same = (abs(mine - value) <= 1e-6 * max(1.0, abs(value)) if isinstance(value, float) and
                        isinstance(mine, (int, float)) else mine == value)
                if not same:
                    bad += 1
                    if bad <= 20:
                        print(f"[grow] {v['name']}: {key} = {mine!r}, the add-on {value!r}")
    print(f'[grow] properties of {checked} variants checked, {bad} differences')
    return bad == 0


def grower_digest():
    """What the grower is: its sources and its compiler's flags (the build script's `$flags` line)."""
    with open(GROWER_BUILD, encoding='utf-8') as f:
        flags = [line.strip() for line in f if line.lstrip().startswith('$flags')]
    return digest(*(read_bytes(f) for f in GROWER_SOURCES), *flags)


def build_grower(grower):
    """Builds the grower unless the one there was built from these sources and flags (`grove_grow.exe.source`)."""
    made = GROWER + '.source'
    if os.path.isfile(GROWER) and read_stamp(made) == grower:
        return
    if os.path.isfile(made):
        os.remove(made)
    subprocess.run(['pwsh', '-NoProfile', '-File', GROWER_BUILD], check=True, stdout=subprocess.DEVNULL)
    write_stamp(made, grower)


def digest(*parts):
    """The SHA-256 of the parts (bytes or text), each ended by a zero byte."""
    h = hashlib.sha256()
    for part in parts:
        h.update(part if isinstance(part, bytes) else part.encode('utf-8'))
        h.update(b'\0')
    return h.hexdigest()


def read_bytes(path):
    with open(path, 'rb') as f:
        return f.read()


def read_stamp(path):
    try:
        with open(path, encoding='ascii') as f:
            return f.read().strip()
    except OSError:
        return None


def write_stamp(path, stamp):
    with open(path, 'w', encoding='ascii', newline='\n') as f:
        f.write(stamp + '\n')


def input_lines(data, recipe, variant, out, threads):
    """A variant's input for the native grower, line by line."""
    values = data.resolve(recipe, variant)
    off = [k for k in UNPORTED if values.get(k)]
    if off:
        raise RuntimeError(f"{variant['name']}: the native grower does not grow {', '.join(off)}")
    twig = values['twig_menu']
    name = variant['name']
    lines = [f"seed {int(variant.get('seed', 1))}", f"height {float(variant['height'])!r}",
             f"max_years {int(variant.get('max_years', 150))}",
             f"crown_base {float(variant.get('crown_base', recipe.get('crown_base', 0.0)))!r}",
             f'threads {threads}', f"species {recipe['species']}", f'variant {name}', f"preset {recipe['preset']}",
             f'twig {twig}', f'twig_data {data.twig_data(twig)}', f"out {os.path.join(out, name + '_raw.json')}"]
    lines += [f'role {r} {o}' for r, o in data.roles(twig).items()]
    for tag, props in (('p', values), ('a', data.added)):
        lines += [f'{tag} {k} {n}' for k, v in sorted(props.items()) if (n := number(v)) is not None]
    return lines


def growing(lines):
    """The input lines that say what grows: all but the threads and the output."""
    return [line for line in lines if not line.startswith(('threads ', 'out '))]


def twig_of(lines):
    return next(line[len('twig_data '):] for line in lines if line.startswith('twig_data '))


def input_stamp(lines, grower):
    """What a raw export grown from these input lines is made of: what they say grows, the twig's data and the
    grower."""
    return digest(grower, '\n'.join(growing(lines)), read_bytes(twig_of(lines)))


def main():
    ap = argparse.ArgumentParser()
    ap.add_argument('--only', default='')
    ap.add_argument('--variants', default='')
    ap.add_argument('--jobs', type=int, default=max(1, (os.cpu_count() or 2) // 2))
    ap.add_argument('--force', action='store_true')
    ap.add_argument('--work', default=WORK)
    ap.add_argument('--addon', action='store_true')
    ap.add_argument('--blender', default=BLENDER)
    ap.add_argument('--twigs', default=TWIGS)
    ap.add_argument('--previews', action='store_true')
    ap.add_argument('--check-props', action='store_true')
    o = ap.parse_args()
    if o.previews and not o.addon:
        raise SystemExit('[grow] --previews needs --addon (a .blend to draw)')
    only = {s for s in o.only.split(',') if s}
    picked = {v for v in o.variants.split(',') if v}
    addon = os.path.join(o.work, 'addon')

    recipes = []
    for name in sorted(os.listdir(os.path.join(HERE, 'recipes'))):
        if name.endswith('.json'):
            path = os.path.join(HERE, 'recipes', name)
            with open(path, encoding='utf-8') as f:
                recipe = json.load(f)
            if not only or recipe['species'] in only:
                recipes.append((path, recipe))
    data = None if o.addon else Data(o.work)
    if o.check_props:
        raise SystemExit(0 if check_props(data or Data(o.work), [r for _, r in recipes]) else 1)

    if o.addon:
        tools_time = max(os.path.getmtime(os.path.join(HERE, n)) for n in ('export_grove.py', 'grove_accel.py'))
    else:
        grower = grower_digest()
        build_grower(grower)
    refused = []
    todo = []
    for path, recipe in recipes:
        sp = recipe['species']
        for v in recipe.get('variants', []):
            if picked and v['name'] not in picked:
                continue
            out = os.path.join(o.work, 'grove', sp)
            raw = os.path.join(out, v['name'] + '_raw.json')
            stamp_path = os.path.join(out, v['name'] + '_raw.stamp')
            stamp = None
            if o.addon:
                if not o.force and os.path.isfile(raw) and os.path.getmtime(raw) >= max(os.path.getmtime(path),
                                                                                        tools_time):
                    continue
            else:
                try:
                    lines = input_lines(data, recipe, v, out, 0)
                except RuntimeError as e:
                    refused.append(str(e))
                    continue
                stamp = input_stamp(lines, grower)
                if not o.force and os.path.isfile(raw) and read_stamp(stamp_path) == stamp:
                    continue
            todo.append((recipe, v, path, out, stamp))
    # The tallest first: they take the longest, and the short ones fill the cores at the end.
    todo.sort(key=lambda t: -float(t[1]['height']))
    jobs = max(1, min(o.jobs, len(todo)))
    threads = max(1, (os.cpu_count() or 2) // jobs)
    print(f"[grow] {len(todo)} variants, {jobs} at a time, {threads} shade threads each"
          f"{', in the add-on' if o.addon else ''}", flush=True)

    def grow(item):
        recipe, v, path, out, stamp = item
        name = v['name']
        os.makedirs(out, exist_ok=True)
        stamp_path = os.path.join(out, name + '_raw.stamp')
        if os.path.isfile(stamp_path):
            os.remove(stamp_path)
        t0 = time.time()
        if o.addon:
            cmd = [o.blender, '--background', '--factory-startup', '--python', os.path.join(HERE, 'export_grove.py'),
                   '--', addon, path, name, out, '--twigs', o.twigs, '--threads', str(threads)]
        else:
            listing = os.path.join(out, name + '.in')
            with open(listing, 'w', encoding='utf-8') as f:
                f.write('\n'.join(input_lines(data, recipe, v, out, threads)) + '\n')
            cmd = [GROWER, listing]
        with open(os.path.join(out, name + '.log'), 'w', encoding='utf-8') as log:
            r = subprocess.run(cmd, stdout=log, stderr=subprocess.STDOUT)
        raw = os.path.join(out, name + '_raw.json')
        if r.returncode or not os.path.isfile(raw) or os.path.getmtime(raw) < t0:
            raise RuntimeError(f'{name}: the grower ended with {r.returncode} (see {name}.log)')
        if stamp:
            write_stamp(stamp_path, stamp)
        if o.previews:
            prev = os.path.join(out, 'prev')
            os.makedirs(prev, exist_ok=True)
            with open(os.path.join(prev, name + '.render.log'), 'w', encoding='utf-8') as log:
                subprocess.run([o.blender, '--background', os.path.join(out, name + '.blend'), '--python',
                                os.path.join(HERE, 'render_views.py'), '--', os.path.join(prev, name)],
                               stdout=log, stderr=subprocess.STDOUT)
        return name, time.time() - t0

    failed = refused
    t0 = time.time()
    if todo and o.addon:
        # The shade library built once, before the processes that load it start.
        subprocess.run([sys.executable, '-I', os.path.join(HERE, 'grove_accel.py')], check=True)
    with concurrent.futures.ThreadPoolExecutor(jobs) as pool:
        for fut in concurrent.futures.as_completed([pool.submit(grow, t) for t in todo]):
            try:
                name, s = fut.result()
                print(f'[grow] {name}: {s:.0f} s', flush=True)
            except RuntimeError as e:
                failed.append(str(e))
    print(f'[grow] done in {time.time() - t0:.0f} s, {len(failed)} failed', flush=True)
    for f in failed:
        print('[grow] ' + f)
    raise SystemExit(1 if failed else 0)


if __name__ == '__main__':
    main()
