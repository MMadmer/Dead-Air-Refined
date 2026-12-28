# Copyright (c) 2026 Grizzly
# Released under the MIT licence, see License.txt
"""Writes ui_looks.xml: which look of the theme stands for which picture of the game's own windows.

    python tools/ui/stock_looks.py --game DIR [--game DIR ...] --descriptions DIR [--descriptions DIR ...]

A window whose layout names a picture of the table is drawn by the look, as long as the picture is the game's own: the
described texture still lies where the game put it and its sheet has a checksum known here (UITheme::Picture). `--game`
are installations whose archives hold the sheets - the original game's, and ours for the sheets redrawn in higher
resolution -; only the game's own archives and Dead Air: Refined's are read. `--descriptions` are unpacked folders of
configs/ui/textures_descr, a later one over an earlier.
"""
import argparse
import importlib.util
import pathlib
import re
import struct
import sys

ROOT = pathlib.Path(__file__).resolve().parents[2]
TABLE = ROOT / 'packaging/dead-air-x64/compatibility/gamedata/configs/ui/ui_looks.xml'

# The look, then the pictures it stands for. A name ends as its use does: a static draws the texture itself, a button
# its `_e`, a frame and a frame line their `_back`.
LOOKS = {
    'button_primary': 'ui_ingame2_mp_bigbuttone_e ui_button_ordinary_e butt_mm_new_e ui_ingame2_repair_button_e '
                      'ui_ingame2_big_inventory_button_e butt_mm_new_h',
    'button': 'ui_button_main01_e ui_button_main02_e ui_button_main03_e ui_ingame2_button_e ui_ingame2_inventory_button_e',
    'tab': 'ui_ingame2_opt_button_1_e ui_ingame2_pda_button_e ui_ingame2_pda_smallbutton_e ui_ingame2_servers_list_button_back '
           'ui_ingame2_servers_list_button_e',
    'check': 'ui_ingame2_checkbox_e ui_checker_e ui_pda_checker_e',
    'field': 'ui_ingame2_edit_box_1_back ui_ingame2_edit_box_2_back ui_ingame2_combobox_linetext_back ui_ingame2_combobox_line_back '
             'ui_ingame2_spin_box_back ui_spiner_back ui_cb_linetext_e_back ui_cb_linetext_h_back ui_ingame2_edit_box_1_e',
    'menu': 'ui_ingame2_listbox_back ui_ingame2_combobox_back ui_cb_listbox_back',
    'case': 'ui_ingame2_message_box ui_frame_error ui_ingame2_screen_4 ui_menu_options_dlg ui_ingame2_main_window '
            ' ui_repair_window ui_arty_window ui_cooking_window ui_craft_window ui_loot_window '
            ' ui_ingame2_repair_panel ui_ingame2_demo_player_main_window',
    'panel': ' ui_ingame2_hint_wnd_main_window_back ',
    'inset': 'ui_tablist_textbox_back ui_ingame2_pda_favorite_weapon_background ui_ingame2_picture_window',
    # Frames that show what lies under them: windows of the game draw these over their contents.
    'outline': 'ui_ingame2_servers_list_frame_back ui_ingame2_opt_buttons_frame ui_ingame2_patroni_hud_main_window',
    'card': 'ui_ingame2_pda_buttons_background_back ui_ingame2_pda_ranking_center_caption_back '
            'ui_ingame2_pda_missionlist_button_rightside_back',
    'tooltip': 'ui_icons_pda_tooltips_back ui_icons_pda_dialog_back',
    'rule': 'ui_ingame2_pda_line_horizontal_back ui_ingame2_pda_line_vertical_back ui_ingame2_pda_map_devider_back '
            'ui_ingame2_pda_map_devider_line ui_pda2_line_d_back ',
    'badge': 'ui_item_count_back',
    'slider': 'ui_slider_e_back ui_ingame2_opt_slider_bar_back',
    'slider_runner': 'ui_slider_button_e ui_ingame2_opt_slider_box_e',
    'scroll_track': 'ui_ingame2_pda_map_scrollbar_vertical_bckgrnd_back ui_ingame2_pda_map_scrollbar_horisontal_bckgrnd_back',
    'scroll_thumb': 'ui_ingame2_pda_map_scrollbar_vertical_box_e_back ui_ingame2_pda_map_scrollbar_horisontal_box_e_back',
    'arrow_up': 'ui_ingame2_pda_map_scrollbar_vertical_top_arrow_e ui_ingame2_spin_box_button_top_e ui_spiner_button_t_e',
    'arrow_down': 'ui_ingame2_pda_map_scrollbar_vertical_bottom_arrow_e ui_ingame2_spin_box_button_bottom_e ui_spiner_button_b_e',
    'arrow_left': 'ui_ingame2_pda_map_scrollbar_horisontal_left_arrow_e ui_ingame2_pda_filtr_arrow_left_e',
    'arrow_right': 'ui_ingame2_pda_map_scrollbar_horisontal_right_arrow_e ui_ingame2_pda_filtr_arrow_right_e',
    'bar_health': 'ui_ingame2_patroni_hud_red_bar',
    'bar_power': 'ui_ingame2_patroni_hud_blue_bar ui_buymenu_progbar ui_ingame2_demo_player_progress_bar '
                 'ui_ingame2_hint_wnd_bar_alfa_line',
}


def archives(game):
    for path in sorted((game / 'database').glob('*.xdb*')):
        if path.name.startswith(('textures.', 'xtra.', 'xtra_dead_air_x64')):
            yield path


def sheet_checksums(games):
    spec = importlib.util.spec_from_file_location('cut_piece', ROOT / 'tools/qa/pieces/cut_piece.py')
    piece = importlib.util.module_from_spec(spec)
    spec.loader.exec_module(piece)
    sums = {}
    for game in games:
        for path in archives(game):
            for name, crc in checksums_of(path, piece):
                sums.setdefault(name, set()).add(crc)
    return sums


def checksums_of(path, piece):
    """What archive_index leaves out: the checksum its header keeps of every file."""
    size = path.stat().st_size
    with open(path, 'rb') as f:
        at = 0
        while at + 8 <= size:
            f.seek(at)
            kind, length = struct.unpack('<II', f.read(8))
            if kind & 0x7fffffff == 1:
                data = f.read(length)
                if kind & 0x80000000:
                    data = piece.lzhuf_decode(data)
                p = 0
                while p + 2 <= len(data):
                    entry, _real, _packed, crc = struct.unpack_from('<HIII', data, p)
                    name = data[p + 14:p + 14 + entry - 16].decode('cp1251').lower()
                    if name.startswith('textures\\') and name.endswith('.dds'):
                        yield name[9:-4], crc
                    p += entry + 2
                return
            at += 8 + length


def described(folders):
    pieces = {}
    for folder in folders:
        for path in sorted(folder.glob('*.xml')):
            text = re.sub(r'<!--.*?-->', '', path.read_bytes().decode('cp1251', 'replace'), flags=re.S)
            sheet = ''
            for kind, attributes in re.findall(r'<(file|texture)\b([^>]*)>', text):
                a = dict(re.findall(r'(\w+)\s*=\s*"([^"]*)"', attributes))
                if kind == 'file':
                    sheet = a.get('name', '').lower()
                elif 'id' in a:
                    pieces[a['id'].lower()] = (a.get('file', sheet).lower(), a.get('x', '0'), a.get('y', '0'))
    return pieces


def main():
    ask = argparse.ArgumentParser(description=__doc__.splitlines()[0])
    ask.add_argument('--game', type=pathlib.Path, action='append', required=True)
    ask.add_argument('--descriptions', type=pathlib.Path, action='append', required=True)
    a = ask.parse_args()

    pieces, sums = described(a.descriptions), sheet_checksums(a.game)
    rows, sheets, unknown = [], set(), []
    for look, names in LOOKS.items():
        for name in names.split():
            if name not in pieces or pieces[name][0] not in sums:
                unknown.append(name)
                continue
            sheet, x, y = pieces[name]
            sheets.add(sheet)
            rows.append(f'    <texture name="{name}" sheet="{sheet}" x="{x}" y="{y}" shape="{look}"/>')
    lines = ['<?xml version="1.0" encoding="utf-8"?>',
             '<!-- Which look of the theme (ui_theme.xml) stands for which picture of the game\'s own windows, and the checksums the',
             '     game\'s own sheets are known by. A mod that ships its own sheet, or draws a picture from another place, keeps what',
             '     it drew. Written by tools/ui/stock_looks.py: a change goes there. -->', '<w>']
    lines += [f'    <sheet name="{s}" checksums="{" ".join(f"{c:08X}" for c in sorted(sums[s]))}"/>' for s in sorted(sheets)]
    lines += rows + ['</w>', '']
    TABLE.write_text('\n'.join(lines), encoding='utf-8', newline='\r\n')
    print(f'{len(rows)} pictures of {len(sheets)} sheets')
    if unknown:
        print('not described by the game: ' + ', '.join(unknown))


if __name__ == '__main__':
    sys.exit(main())
