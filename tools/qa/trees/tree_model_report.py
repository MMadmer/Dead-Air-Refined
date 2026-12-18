"""Tables the cost and the pictures of tree_look runs (tools/qa/water/tree_look.lua).

    python -I tree_model_report.py <run folder> [<run folder> ...] [--budget] [--sheet <png>]

A run folder holds log.txt and the shots 00.jpg, 01.jpg, ... written by Run-WaterQa.ps1. Per shot the table takes the
last [gpu] line before the shot's "tree shot" line and the first "SpeedTree models:" line after it.
"""
import argparse
import os
import re
import sys

# The accepted numbers (docs/dead-air/TREES.md, "Checking a model"), in milliseconds, on the player's settings
# (Run-ContentProbe.ps1 -Settings): the oak's measured ones with a margin, so a species that costs more than the oak
# fails.
BUDGET = (('frame', 29.0), ('trees', 2.9), ('shadow', 0.6), ('trees_cpu', 0.5))

SHOT = re.compile(r'\[qa\] tree shot (\d+) (.*)')
LEVEL = re.compile(r'\bL(\d+) (\d+) trees (\d+) triangles')
COLUMNS = ('frame', 'sun', 'trees', 'trees_bb', 'trees_cpu', 'lights', 'shadow')
# What a shot's r__gpu_log line must hold for the shot to be judged at all.
MEASURED = ('frame', 'trees', 'trees_cpu')


def field(line, key):
    """The first value of `key=` in a log line, matched as a whole word; None when the line has none."""
    found = re.search(r'(?<![\w])%s=(-?[\d.]+)' % re.escape(key), line)
    return float(found.group(1)) if found else None


def split_step(label):
    """A step label '<metres>|<command>|...' as its commands, the distance left out."""
    return [part.strip() for part in label.split('|')[1:]]


def command_value(commands, name):
    for command in commands:
        words = command.split()
        if len(words) == 2 and words[0] == name:
            return words[1]
    return None


def read_run(folder):
    """The shots of one run as dicts (run, number, step, commands, the measured fields and the levels) and whether the
    scenario reached its end."""
    path = os.path.join(folder, 'log.txt')
    with open(path, encoding='cp1251', errors='replace') as f:
        lines = f.read().splitlines()
    shots = []
    gpu = None
    done = False
    for line in lines:
        if ' [gpu] ' in line and 'frame=' in line:
            gpu = line
            continue
        if '[qa] tree begin' in line:
            # A shot is measured by the lines between its own markers.
            gpu = None
            continue
        done = done or '[qa] tree DONE' in line
        found = SHOT.search(line)
        if found:
            shots.append({'run': os.path.basename(os.path.normpath(folder)), 'number': int(found.group(1)),
                          'folder': folder, 'step': found.group(2).strip(), 'gpu': gpu, 'models': None})
        elif 'SpeedTree models:' in line and shots and shots[-1]['models'] is None:
            shots[-1]['models'] = line
    for shot in shots:
        gpu = shot['gpu'] or ''
        shot['commands'] = split_step(shot['step'])
        for key in COLUMNS[:-1]:
            shot[key] = field(gpu, key)
        levels = LEVEL.findall(shot['models'] or '')
        shot['levels'] = ' '.join('L%s %s/%s' % (k, n, t) for k, n, t in levels) if levels else None
    return shots, done


def add_shadow_cost(shots):
    """The trees' sun-shadow cost on the row of a step and its twin that differs only by `r__dbg_trees 512`."""
    def key(shot):
        return (shot['step'].split('|')[0], tuple(c for c in shot['commands'] if not c.startswith('r__dbg_trees')))

    without = {}
    for shot in shots:
        if command_value(shot['commands'], 'r__dbg_trees') == '512':
            without[key(shot)] = shot
    for shot in shots:
        shot['shadow'] = None
        twin = without.get(key(shot))
        if twin and command_value(shot['commands'], 'r__dbg_trees') in (None, '0') \
                and shot['sun'] is not None and twin['sun'] is not None:
            shot['shadow'] = shot['sun'] - twin['sun']


def judged(shot):
    """Whether the row is a plain view of the trees as the game draws them, which the budget is about."""
    commands = shot['commands']
    return (command_value(commands, 'r__dbg_trees') in (None, '0') and command_value(commands, 'r__trees') != '0'
            and command_value(commands, 'r__trees_st_lod') in (None, '-1'))


def cell(value):
    return '-' if value is None else '%.3f' % value


def table(shots):
    header = ['run', 'step'] + list(COLUMNS) + ['levels (trees/triangles)']
    rows = [[s['run'], s['step']] + [cell(s[k]) for k in COLUMNS] + [s['levels'] or '-'] for s in shots]
    widths = [max(len(r[i]) for r in [header] + rows) for i in range(len(header))]
    out = []
    for row in [header] + rows:
        out.append('  '.join(c.ljust(w) if i < 2 or i == len(row) - 1 else c.rjust(w)
                             for i, (c, w) in enumerate(zip(row, widths))).rstrip())
    return '\n'.join(out)


def over_budget(runs):
    """What breaks the accepted numbers in `runs` (name, shots, finished): a run that did not reach its end or has no
    judged shot is broken as a whole, since a crash must not pass for a kept budget."""
    broken = []
    for name, shots, done in runs:
        if not done:
            broken.append('%s: the run did not reach its end' % name)
        # A run's first shot is taken while the level still warms up.
        rows = [shot for shot in shots[1:] if judged(shot)]
        if not rows:
            broken.append('%s: no shot to judge' % name)
        for shot in rows:
            missing = [key for key in MEASURED if shot[key] is None]
            if missing:
                broken.append('%s [%s]: no %s measured' % (name, shot['step'], ', '.join(missing)))
            for key, limit in BUDGET:
                if shot[key] is not None and shot[key] > limit:
                    broken.append('%s [%s]: %s %.3f ms is over %.3f ms' % (name, shot['step'], key, shot[key], limit))
    return broken


def write_sheet(shots, path):
    """The shots of the same number side by side, a row per number, each captioned with its run and step."""
    from PIL import Image, ImageDraw

    width, caption = 640, 22
    numbers = sorted({s['number'] for s in shots})
    runs = list(dict.fromkeys(s['run'] for s in shots))
    cells = {}
    for shot in shots:
        file = os.path.join(shot['folder'], '%02d.jpg' % (shot['number'] - 1))
        if os.path.isfile(file):
            image = Image.open(file).convert('RGB')
            cells[(shot['run'], shot['number'])] = (image.resize((width, max(1, image.height * width // image.width))),
                                                    '%s  %s' % (shot['run'], shot['step']))
    if not cells:
        raise SystemExit('no shot pictures found for the sheet')
    height = max(image.height for image, _ in cells.values())
    sheet = Image.new('RGB', (width * len(runs), (height + caption) * len(numbers)), (24, 24, 24))
    draw = ImageDraw.Draw(sheet)
    for row, number in enumerate(numbers):
        for column, run in enumerate(runs):
            if (run, number) in cells:
                image, text = cells[(run, number)]
                x, y = column * width, row * (height + caption)
                draw.text((x + 4, y + 4), text, fill=(235, 235, 235))
                sheet.paste(image, (x, y + caption))
    sheet.save(path)


def main():
    parser = argparse.ArgumentParser(description=__doc__.split('\n')[0])
    parser.add_argument('runs', nargs='+', help='run folders holding log.txt')
    parser.add_argument('--budget', action='store_true', help='exit with 1 when a plain row breaks the accepted numbers')
    parser.add_argument('--sheet', help='write the runs\' shots of each number side by side into this PNG')
    args = parser.parse_args()

    shots, runs = [], []
    for folder in args.runs:
        run, done = read_run(folder)
        add_shadow_cost(run)
        shots += run
        runs.append((os.path.basename(os.path.normpath(folder)), run, done))
    print(table(shots))
    if args.sheet:
        write_sheet(shots, args.sheet)
    if args.budget:
        broken = over_budget(runs)
        for line in broken:
            print('BUDGET: ' + line)
        print('budget: %s' % ('%d numbers broken' % len(broken) if broken else 'kept'))
        return 1 if broken else 0
    return 0


if __name__ == '__main__':
    sys.exit(main())
