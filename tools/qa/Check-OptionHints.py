"""Check that every settings screen has a hover hint on every setting, and its texts, in every language.

The options dialog (ui_mm_opt_main.script, the same dialog from the main menu and from the pause
menu) and the weather dialog of the main menu (atmosfear_options.script) show a hint when the cursor
rests on a row. A hint is a string id, translated when it is shown: an id no string table has
shows nothing. This walks every place the two dialogs take a hint from and asks the table of every
language the overlay has:

- the four files of rows, configs\\dead_air_x64_<file>_options.ltx (dead_air_x64_option_list.script):
  every [rows] entry of video, sound and controls has the hint st_da_x64_<file>_hint_<row>, one of
  gameplay ui_mm_<row>_hint, unless the file's [hints] names another; what a closed row says is a hint
  too: its `off=`, and the ids the scripts of the rows name;
- the key list on the Controls page: every action of ui_keybinding.xml, and kb_map, which the
  engine adds when the file lacks it: <caption id>_hint;
- Game: every option the scripts put into gameplay_options (the effective copy of each script, the
  stock layers included) but the [hidden] ones of dead_air_x64_gameplay_options.ltx:
  ui_mm_<option>_hint, or the option's own `hint` field;
- the weather dialog: the rows of its events page (EVENTS of atmosfear_options.script, three
  settings each), the one hint of its per-level rows and the one row of its seasons page;
- every `hint` attribute in ui_mm_opt.xml and ui_mm_opt_16.xml.

What those screens show is checked in every language as well: the headers of the sections of
configs\\dead_air_x64_option_pages.ltx, row captions (with the files' [captions] and the Game options'
own), the values and buttons the files name, the colour presets, the key list's groups and actions, the levels and
lists of the weather dialog, the texts the dialogs' nodes carry (tabs, buttons, column captions), the
questions the options dialog asks (message_box_options_*.xml), and the entries of the video page's lists - an entry is the string
st_opt_<token>, else <token>, as the engine's combo box looks it up (a number shows as it is). The
seasons page is the overlay's alone, so its texts are checked even without the stock layers: the
entries ui_mm_season_<token> of the SEASONS table, which must also be the r__season tokens of
src/xrEngine/da_season.cpp in the same order, and the list must open to all of them in both layouts
(list_length). The
hints of Sound, Controls, the key list and the weather dialog are the overlay's: no later file may
override them. No hint may hold an em dash: the hint popup's font on the 4:3 layout has none and
leaves a gap.

    python tools\\qa\\Check-OptionHints.py [--stock <unpacked game archives>]

The string tables are folded like CStringTable::Init: the engine's own strings (res\\gamedata) first,
then the game's files by name, the overlay over the stock layers. The stock layers are the game's
archives unpacked (configs, xtra, dar2 - lowest first; by default ..\\_work\\da_unpack next to the
repository). Without them only the overlay is read: the Game rows the stock scripts add, the key list,
the levels of the weather dialog and the texts only the game has go unchecked. Prints every gap and exits 1;
exits 0 when there is none.
"""
import argparse
import pathlib
import re
import sys
import xml.etree.ElementTree as ET

REPO = pathlib.Path(__file__).resolve().parents[2]
sys.path.insert(0, str(REPO / 'tools'))
import places  # noqa: E402

OVERLAY = REPO / 'packaging' / 'dead-air-x64' / 'compatibility' / 'gamedata'
ENGINE_GAMEDATA = REPO / 'res' / 'gamedata'
LANGUAGES = sorted(path.parent.name for path in (OVERLAY / 'configs' / 'text').glob('*/language.ltx'))
ENGINE_TEXTS = ('grizzly.xml', 'openxray.xml')
# The groups of checks that are hints, not captions.
HINT_GROUPS = ('video', 'sound', 'controls', 'keys', 'gameplay', 'game', 'weather', 'xml')
UI_FILES = ('ui_mm_opt.xml', 'ui_mm_opt_16.xml')
PAGES = OVERLAY / 'configs' / 'dead_air_x64_option_pages.ltx'
QUESTIONS = ('apply', 'defaults', 'keep', 'restart')
# The scripts of the rows, which name texts of their own.
ROW_SCRIPTS = ('dead_air_x64_option_list', 'dead_air_x64_option_rows', 'dead_air_x64_option_pages', 'ui_mm_opt_video',
               'ui_mm_opt_sound', 'ui_mm_opt_controls', 'ui_mm_opt_gameplay')
WEATHER_UI_FILES = ('ui_mm_atmosfear_options.xml', 'ui_mm_atmosfear_options_16.xml')

# The video page's lists and the engine's token arrays behind them: (source, array).
VIDEO_CONSOLE = 'src/Layers/Vulkan/Deferred/xrRender_console.cpp'
VIDEO_TOKENS = {
    'vid_window_mode': ('src/xrEngine/xr_ioc_cmd.cpp', 'vid_window_mode_token'),
    'vid_fps_limit': ('src/xrEngine/xr_ioc_cmd.cpp', 'fpsLimitTokens'),
    '_preset': (VIDEO_CONSOLE, 'qpreset_token'),
    'r__aa': (VIDEO_CONSOLE, 'qaa_token'),
    'r__fsr': (VIDEO_CONSOLE, 'qfsr_token'),
    'r__dlss': (VIDEO_CONSOLE, 'qdlss_token'),
    'r__dlss_model': (VIDEO_CONSOLE, 'qdlss_model_token'),
    'r__xess': (VIDEO_CONSOLE, 'qxess_token'),
    'r__framegen': (VIDEO_CONSOLE, 'qframegen_token'),
    'r__low_latency': (VIDEO_CONSOLE, 'qlow_latency_token'),
    'r__hdr_output': (VIDEO_CONSOLE, 'qhdr_output_token'),
    'r__rt_quality': (VIDEO_CONSOLE, 'qrt_quality_token'),
}


def layers(stock, kind):
    """Folders of one kind ('configs' or 'scripts'), lowest priority first."""
    found = []
    if stock:
        found += [stock / 'configs' / 'configs' if kind == 'configs' else stock / 'configs' / kind,
                  stock / 'xtra' / kind, stock / 'dar2' / kind]
    found.append(OVERLAY / kind)
    return [f for f in found if f.is_dir()]


def effective_files(folders, pattern):
    """name -> path of the highest layer that has it, as the game's file system resolves it."""
    files = {}
    for folder in folders:
        for path in folder.glob(pattern):
            files[path.name.lower()] = path
    return files


def read_strings(path, strict):
    data = path.read_bytes()
    try:
        root = ET.fromstring(data)
    except ET.ParseError as error:
        if strict:
            raise SystemExit(f'{path}: {error}')
        # Stock files are not always well-formed; the engine's parser forgives what this does.
        text = data.decode('cp1251', 'replace')
        return {m.group(1): m.group(2) for m in
                re.finditer(r'<string\s+id="([^"]+)"\s*>\s*<text>(.*?)</text>', text, re.S)}
    return {s.get('id'): (s.findtext('text') or '') for s in root.iter('string')}


def string_table(stock, language):
    """id -> (text, file), folded like CStringTable::Init: the engine's own file first, then by name."""
    folders = [ENGINE_GAMEDATA / 'configs'] + layers(stock, 'configs')
    files = effective_files([f / 'text' / language for f in folders], '*.xml')
    names = sorted(files, key=lambda n: (n not in ENGINE_TEXTS, n))
    table = {}
    for name in names:
        path = files[name]
        for key, text in read_strings(path, OVERLAY in path.parents).items():
            table[key] = (text, path)
    return table


def ini_section(path, section):
    """Lines of an ltx section as (key, value), comments dropped."""
    lines, inside = [], False
    for raw in path.read_text('cp1251', errors='replace').splitlines():
        line = raw.split(';', 1)[0].strip()
        if not line:
            continue
        if line.startswith('['):
            inside = line[1:line.index(']')] == section
            continue
        if inside:
            key, _, value = line.partition('=')
            lines.append((key.strip(), value.strip()))
    return lines


def ini_list(path, section, key):
    return [item for k, value in ini_section(path, section) if k == key for item in re.findall(r'[^,\s]+', value)]


def lua_text(path):
    # Comments out, strings kept: a commented-out option is not a row.
    text = path.read_text('cp1251', errors='replace')
    text = re.sub(r'--\[(=*)\[.*?\]\1\]', '', text, flags=re.S)
    return re.sub(r'--[^\n]*', '', text)


def table_body(text, start):
    """The text of the Lua table constructor opening at text[start] == '{'."""
    depth, i, quote = 0, start, None
    while i < len(text):
        c = text[i]
        if quote:
            if c == '\\':
                i += 1
            elif c == quote:
                quote = None
        elif c in '"\'':
            quote = c
        elif c == '{':
            depth += 1
        elif c == '}':
            depth -= 1
            if depth == 0:
                return text[start:i + 1]
        i += 1
    return text[start:]


class Source:
    """A file of rows: what each is, its captions and hints."""

    def __init__(self, name, hint_rule):
        self.name = name
        self.ltx = OVERLAY / 'configs' / f'dead_air_x64_{name}_options.ltx'
        self.rows = dict(ini_section(self.ltx, 'rows'))
        self.captions = dict(ini_section(self.ltx, 'captions'))
        self.own_hints = dict(ini_section(self.ltx, 'hints'))
        self.hint_rule = hint_rule

    def hints(self):
        closed = [m for spec in self.rows.values() for m in re.findall(r'\boff=(\w+)', spec)]
        return [self.own_hints.get(row, self.hint_rule.format(row)) for row in self.rows] + sorted(set(closed))

    def texts(self):
        values = [m for spec in self.rows.values() for m in re.findall(r'(?:\b(?:zero|text)=|\b\d+:|\b[a-z]+:)((?:st|ui)_\w+)', spec)]
        presets = [f'ui_mm_color_preset_{preset}' for preset in ini_list(self.ltx, 'color_presets', 'order')]
        return [self.captions.get(row, f'ui_mm_{row}') for row in self.rows] + sorted(set(values)) + presets


def section_headers():
    """Text ids of the headers of the sections. A section of the keys is a group of ui_keybinding.xml: its name is the id."""
    groups = []
    for page in ini_list(PAGES, 'pages', 'order'):
        groups += ini_list(PAGES, f'page_{page}', 'groups')
    return [group if group.startswith('kb_grp_') else f'ui_mm_grp_{group}' for group in groups]


def keybinding(stock):
    """(groups, [(caption id, action)]) of the effective ui_keybinding.xml, kb_map included."""
    path = effective_files(layers(stock, 'configs'), 'ui/ui_keybinding.xml').get('ui_keybinding.xml')
    if not path:
        if stock:
            raise SystemExit('no ui_keybinding.xml in any layer - is --stock right?')
        return [], []
    root = ET.fromstring(path.read_bytes())
    groups = [group.get('name') for group in root.iter('group')]
    commands = [(c.get('id'), c.get('exe')) for c in root.iter('command')]
    # FillUpList and key_binding_actions() add the PDA map row when the file has none.
    if 'map' not in {exe for _, exe in commands}:
        commands.append(('kb_map', 'map'))
    return groups, commands


def game_rows(stock):
    """[(hint id, caption id)] of the rows the scripts put into gameplay_options."""
    ltx = OVERLAY / 'configs' / 'dead_air_x64_gameplay_options.ltx'
    hidden = {key for key, _ in ini_section(ltx, 'hidden')}
    captions, hints = dict(ini_section(ltx, 'captions')), dict(ini_section(ltx, 'hints'))
    rows = {}
    for path in effective_files(layers(stock, 'scripts'), '*.script').values():
        text = lua_text(path)
        for m in re.finditer(r'gameplay_options\s*\[\s*"([^"]+)"\s*\]\s*=\s*\{', text):
            key = m.group(1)
            if key in hidden:
                continue
            body = table_body(text, m.end() - 1)
            hint = re.search(r'\bhint\s*=\s*"([^"]+)"', body)
            caption = re.search(r'\bcaption\s*=\s*"([^"]+)"', body)
            rows[key] = (hint.group(1) if hint else hints.get(key, f'ui_mm_{key}_hint'),
                         caption.group(1) if caption else captions.get(key, f'ui_mm_{key}'))
    return [rows[key] for key in sorted(rows)]


def xml_roots(names):
    return [ET.fromstring((OVERLAY / 'configs' / 'ui' / name).read_bytes()) for name in names]


def xml_hints():
    return sorted({node.get('hint') for root in xml_roots(UI_FILES) for node in root.iter() if node.get('hint')})


def node_texts(names, *paths):
    """Text ids of the nodes under these paths in the given xml files."""
    ids = set()
    for root in xml_roots(names):
        for path in paths:
            for node in root.findall(path):
                ids |= {t.text.strip() for t in node.iter('text') if t.text and t.text.strip()}
    return sorted(ids)


def weather_dialog(stock):
    """(hints, texts) of the weather dialog: its rows, headers, lists, levels and nodes."""
    script = lua_text(OVERLAY / 'scripts' / 'atmosfear_options.script')
    prefix = re.search(r'local\s+HINTS\s*=\s*"([^"]+)"', script).group(1)
    events = re.findall(r'\{\s*id\s*=\s*"(\w+)"\s*,\s*title\s*=\s*"(\w+)"\s*\}', script)
    if not events:
        raise SystemExit('atmosfear_options.script: no EVENTS table - has the page changed?')
    rows = [row for event, _ in events for row in (f'enable_{event}', f'{event}_freq', f'{event}_task')]
    hints = [prefix + row for row in rows] + [prefix + 'period']
    texts = [title for _, title in events] + re.findall(r'"(ui_mm_(?:grp_)?af_\w+)"', script)

    # The entries of its lists: st_<key> of the list_<row> sections, and of list_periods.
    settings = effective_files(layers(stock, 'configs'), 'atmosfear_default_settings.ltx').get('atmosfear_default_settings.ltx')
    if settings:
        for section in [f'list_{event}_{s}' for event, _ in events for s in ('freq', 'task')] + ['list_periods']:
            texts += [f'st_{key}' for key, _ in ini_section(settings, section)]

    # The levels it lists: game_maps_single.ltx's single-player levels whose weather is AtmosFear.
    maps = effective_files(layers(stock, 'configs'), 'game_maps_single.ltx').get('game_maps_single.ltx')
    if maps:
        for level, _ in ini_section(maps, 'level_maps_single'):
            if dict(ini_section(maps, level)).get('weathers') == 'atmosfear':
                texts.append(level)

    texts += node_texts(WEATHER_UI_FILES, 'main_dialog/btn_accept', 'main_dialog/btn_cancel',
                        'main_dialog/btn_weather_options', 'main_dialog/btn_event_options',
                        'event_page', 'weather_page')
    return hints, texts


def season_page():
    """(hints, texts, gaps) of the weather dialog's seasons page: the time of year (r__season), the day of the chosen month
    (r__season_day: a hint of its own while a calendar greys the row out) and the climate's weather (r__season_weather)."""
    script = lua_text(OVERLAY / 'scripts' / 'dead_air_x64_season_page.script')
    prefix = re.search(r'local\s+HINTS\s*=\s*"([^"]+)"', script).group(1)
    seasons = re.search(r'local\s+SEASONS\s*=\s*\{([^}]*)\}', script)
    if not seasons:
        raise SystemExit('dead_air_x64_season_page.script: no SEASONS table - has the page changed?')
    tokens = re.findall(r'"(\w+)"', seasons.group(1))
    rows = re.findall(r'list\.new_row\(self,\s*xml,\s*"(\w+)",\s*"season",\s*"(\w+)"', script)
    texts = ([f'ui_mm_season_{token}' for token in tokens] + [caption for _, caption in rows] + ['st_cap_af_season_options']
             + node_texts(WEATHER_UI_FILES, 'main_dialog/btn_season_options', 'season_page'))
    gaps = []
    # The menu sends its tokens to r__season: the engine must know each, in the list's order.
    engine = (REPO / 'src' / 'xrEngine' / 'da_season.cpp').read_text('utf-8', errors='replace')
    array = re.search(r'season_token\[\]\s*=\s*\{(.*?)\};', engine, re.S)
    engine_tokens = re.findall(r'\{\s*"(\w+)"', array.group(1)) if array else []
    if engine_tokens != tokens:
        gaps.append(f'seasons: SEASONS {tokens} differs from the r__season tokens {engine_tokens} of da_season.cpp')
    # The open list must show every entry: the scroll view around the page clips a longer one.
    for root, name in zip(xml_roots(WEATHER_UI_FILES), WEATHER_UI_FILES):
        node = root.find('season_page/list_season')
        length = int(node.get('list_length', '4')) if node is not None else 0
        if length != len(tokens):
            gaps.append(f'seasons: {name} season_page/list_season has list_length {length}, the list has {len(tokens)}')
    return [prefix + row for row, _ in rows] + [prefix + 'season_day_calendar'], texts, gaps


def video_list_entries():
    """(label ids, tokens) of the video page's lists: st_opt_<token> first, then the token itself."""
    entries = []
    for command, (source, array) in VIDEO_TOKENS.items():
        text = (REPO / source).read_text('utf-8', errors='replace')
        m = re.search(re.escape(array) + r'\s*\[\s*\]\s*=\s*\{(.*?)\n\s*\};', text, re.S)
        if not m:
            raise SystemExit(f'{source}: no token array {array}')
        tokens = re.findall(r'\{\s*"([^"]+)"', m.group(1))
        entries += [(command, token) for token in tokens if not token.isdigit()]
    return entries


def main():
    parser = argparse.ArgumentParser(description=__doc__.split('\n\n')[0])
    parser.add_argument('--stock', type=pathlib.Path, default=places.known('unpacked'))
    args = parser.parse_args()
    stock = args.stock if args.stock and (args.stock / 'configs').is_dir() else None
    if not stock:
        print(f'note: no stock layers ({args.stock or "tools/places.py unpacked"}); the stock Game rows, the key list, the levels and the stock texts are skipped')

    tables = {language: string_table(stock, language) for language in LANGUAGES}
    video, sound, controls = (Source(name, f'st_da_x64_{name}_hint_{{}}') for name in ('video', 'sound', 'controls'))
    gameplay = Source('gameplay', 'ui_mm_{}_hint')
    key_groups, key_actions = keybinding(stock)
    # An id that ends in "_" is the beginning of one, made whole when it is shown.
    named = sorted({m for name in ROW_SCRIPTS for m in
                    re.findall(r'"((?:st_da_|st_opt_|ui_mm_)\w*[a-z0-9])"', lua_text(OVERLAY / 'scripts' / f'{name}.script'))})
    named_hints = [m for m in named if '_hint' in m]
    game = game_rows(stock)
    weather_hints, weather_texts = weather_dialog(stock)
    season_hints, season_texts, season_gaps = season_page()

    # (group, ids, own): a hint of the overlay's own must come from the overlay. Every hint shows in the
    # popup's font, which on the 4:3 layout draws no em dash.
    checks = [
        ('video', video.hints() + [m for m in named_hints if m.startswith('st_da_x64_video_')], False),
        ('sound', sound.hints(), True),
        ('controls', controls.hints(), True),
        ('keys', [f'{caption}_hint' for caption, _ in key_actions], True),
        ('gameplay', gameplay.hints() + [m for m in named_hints if not m.startswith('st_da_x64_video_')], False),
        ('game', [hint for hint, _ in game], False),
        ('weather', weather_hints + season_hints, True),
        ('season-texts', sorted(set(season_texts)), True),
        ('xml', xml_hints(), False),
    ]
    if stock:
        frame = (node_texts(UI_FILES, 'main_dialog/tab', 'main_dialog/btn_accept', 'main_dialog/btn_cancel',
                            'sound_page', 'controls_page', 'tab_sound/tab_captioning')
                 + node_texts([f'message_box_options_{q}{wide}.xml' for q in QUESTIONS for wide in ('', '_16')], '.'))
        checks += [
            ('texts', sorted(set(
                video.texts() + sound.texts() + controls.texts() + gameplay.texts() + section_headers() + key_groups
                + [m for m in named if m not in named_hints]
                + [controls.captions.get(caption, caption) for caption, _ in key_actions])), False),
            ('game-captions', sorted({caption for _, caption in game}), False),
            ('weather-texts', sorted(set(weather_texts)), False),
            ('frame', sorted(set(frame)), False),
        ]

    gaps = list(season_gaps)
    for group, ids, own in checks:
        for hint in ids:
            for language in LANGUAGES:
                text, path = tables[language].get(hint, ('', None))
                text = ' '.join(text.split())
                if not text:
                    gaps.append(f'{group}: {hint} has no {language} text')
                elif own and OVERLAY not in path.parents:
                    gaps.append(f'{group}: {hint} ({language}) is overridden by {path}')
                elif group in HINT_GROUPS and '—' in text:
                    gaps.append(f'{group}: {hint} ({language}) has an em dash, which the 4:3 hint font does not draw')

    # The names of the presets are the game's own strings.
    entries = [entry for entry in video_list_entries() if stock or entry[0] != '_preset']
    for command, token in entries:
        for language in LANGUAGES:
            if not any(tables[language].get(key, ('', None))[0].strip() for key in (f'st_opt_{token}', token)):
                gaps.append(f'video-lists: {command} entry {token} has no {language} text')

    for gap in gaps:
        print(gap)
    print('ids checked: ' + ', '.join(f'{group} {len(ids)}' for group, ids, _ in checks)
          + f', video-lists {len(entries)}; gaps: {len(gaps)}')
    return 1 if gaps else 0


if __name__ == '__main__':
    sys.exit(main())
