# Copyright (c) 2026 Grizzly
# Released under the MIT licence, see License.txt
"""The window of the developer, of the thing in the hands and of the effects: ui_debug_main.xml and its pair for the wide
screen.

    python tools/ui/developer_layout.py

What the pages hold counts from the corner of tab_size. ln, picture, words and square are patterns the script repeats or
measures by: a line of the log, the picture and the name in a row, one cell of the sheet of icons. The nodes under "the
original's" are not used by the script that ships; a script of a mod written for the original finds them there.
"""
import layout
from layout import AIR, BAR, POST, STRIP, U, num

TOP = POST + 62 + POST
HIGH = 1080 - 2 * (AIR - POST)
DEEP = HIGH - TOP - POST - STRIP - BAR
PAGE_W = 946
LIST_W = 420
X = LIST_W + 34
FORM_W = PAGE_W - X - 20
CELL = 33


def field(p, tag, x, y, w, h=44, align='l', **attrs):
    with p.node(tag, x, y, w, h, shape='field', **{'max_symb_count': 256, **attrs}):
        p.words(align=align, x_=num(12 * U * p.kx) if align == 'l' else None)


def written(p, name, x, y, w, words):
    p.text('cap_' + name, x, y, w, 26, words, size=19, color='text_dim')
    field(p, 'fld_' + name, x, y + 28, w)


def combo(p, tag, x, y, w, h=44, length=14):
    with p.node(tag, x, y, w, h, list_length=length):
        p.leaf('list_font', **p.font(20, False), color='$text')


def rows(p, tag, x, y, w, h, step):
    with p.node(tag, x, y, w, h, item_height=num(step * U), always_show_scroll=0, scroll_profile='thin'):
        p.leaf('font', **p.font(20, False), color='$text')
        p.leaf('item', shape='row')


def sections(p):
    """The group and its sections, over the whole height of the page."""
    with p.node('list_frame', 0, 0, LIST_W + POST, DEEP):
        p.post(LIST_W, 0, DEEP)
    combo(p, 'list_sections', 16, 14, LIST_W - 32)
    rows(p, 'list', 0, 68, LIST_W - 4, DEEP - 74, 60)
    p.leaf('picture', 12, 6, 92, 48)
    p.leaf('words', 116, 0, LIST_W - 140, 60)


def number(p, name, y, words):
    p.text('cap_' + name, X, y, 230, 44, words, color='text_dim')
    p.button('less_' + name, X + FORM_W - 230, y, 50, '-', h=44)
    field(p, 'fld_' + name, X + FORM_W - 174, y, 118, align='c', max_symb_count=6)
    p.button('more_' + name, X + FORM_W - 50, y, 50, '+', h=44)


def spawner(p):
    sections(p)
    p.plain(X, 14, FORM_W, 296, 'inset')
    p.leaf('item', X + 16, 30, FORM_W - 32, 264)
    p.check('check_own_to_actor', X, 334, FORM_W, 'st_dev_to_actor')
    written(p, 'spawn', X, 380, FORM_W, 'st_dev_sections')
    p.button('btn_spawn', X, 472, FORM_W, 'st_dev_create', h=50, style='button_primary')
    p.bar(LIST_W + POST, 550, PAGE_W - LIST_W - POST)
    written(p, 'spawn_squad', X, 574, FORM_W, 'st_dev_squad')
    p.text('cap_smarts', X, 664, FORM_W, 26, 'st_dev_place', size=19, color='text_dim')
    combo(p, 'list_smarts', X, 692, FORM_W, length=6)
    p.button('btn_spawn_squad', X, 768, FORM_W, 'st_dev_create_squad', h=50, style='button_primary')
    p.comment("The original's")
    written(p, 'spawn_smart', X, 664, FORM_W, 'st_dev_place')


def editor(p):
    sections(p)
    p.leaf('icon_back', X, 14, FORM_W, 250, shape='inset')
    p.leaf('icon', X, 14, 88, 88, stretch=1)
    p.leaf('icon_addon', X, 14, 88, 88, stretch=1)
    for i, (name, words) in enumerate((('x', 'st_dev_column'), ('y', 'st_dev_row'), ('w', 'st_dev_width'), ('h', 'st_dev_height'))):
        number(p, name, 286 + i * 52, words)
    p.bar(LIST_W + POST, 510, PAGE_W - LIST_W - POST)
    combo(p, 'list_addon', X, 536, FORM_W, length=6)
    number(p, 'addon_x', 596, 'st_dev_right')
    number(p, 'addon_y', 648, 'st_dev_down')
    for tag, kind, color, words in (('said', 'check', 'good', 'st_dev_saved'), ('refused', 'cross', 'negative', 'st_dev_not_saved')):
        with p.node(tag, X, 726, FORM_W, 28):
            p.sign('auto_static', 0, 5, 18, kind, color)
            p.words(words, 19, color, x_=num(26 * U * p.kx))
    p.button('btn_save', X, 768, FORM_W, 'st_dev_save', h=50, style='button_primary')


def thing(p):
    x, w, face = 24, PAGE_W - 48, 430
    fx, fw, half = x + face + 24, w - face - 24, (w - 16) / 2
    written(p, 'find', x, 14, w - 276, 'st_dev_find')
    p.button('btn_find', x + w - 260, 42, 260, 'st_dev_find_nearest', h=44, accel='ui_action_2')
    p.bar(0, 110, PAGE_W)
    p.leaf('face_back', x, 142, face, 540, shape='portrait_frame')
    p.leaf('face', x + 3, 145, face - 6, 534, stretch=1)
    for i, (name, words) in enumerate((('id', 'st_dev_number'), ('section', 'st_dev_section'), ('logic', 'st_dev_logic'), ('filename', 'st_dev_logic_file'))):
        written(p, name, fx, 138 + i * 112, fw, words)
    p.button('btn_reload', fx, 632, fw, 'st_dev_reload', h=50)
    p.button('btn_set', x, 720, half, 'st_dev_set', h=54, style='button_primary')
    p.button('btn_revert', x + half + 16, 720, half, 'st_dev_revert', h=54)
    p.comment("The original's")
    p.leaf('cap_reload', fx, 570, fw, 8)
    field(p, 'fld_reload', fx, 582, fw)


def more(p):
    x, w, half, top, foot = 24, PAGE_W - 48, PAGE_W / 2, 126, DEEP - 76
    written(p, 'execute_string', x, 14, w - 236, 'st_dev_script')
    p.button('btn_execute_string', x + w - 220, 42, 220, 'st_dev_run', h=44, style='button_primary')
    p.bar(0, 110, PAGE_W)
    with p.node('anim_frame', 0, 110, half, DEEP - 110):
        p.plain(half - 6, 0, BAR, DEEP - 110, 'post')
    rows(p, 'anim_list', 0, top, half - 10, foot - top - 4, 44)
    p.leaf('list_frame', half, 110, half, 8)
    rows(p, 'list', half + 6, top, half - 10, foot - top - 4, 44)
    p.bar(0, foot, PAGE_W)
    p.comment("The original's")
    p.leaf('cap_anim', 0, 110, half, 8)
    p.leaf('cap_jump_level', half, 110, half, 8)


def in_hands(p):
    """What an actor holds and where: a small window at the edge, the actor in the world carries out what is written in it."""
    w, y = 520, 92
    x, inner = POST + 20, w - 2 * POST - 40
    part = (inner - 24) / 3
    with p.node('file_item'):
        p.leaf('main', 0, 0, p.W, p.H)
    with p.window('form', w, 560, 'st_dev_in_hands', x=p.W - w - 60, y=60, hints=False):
        combo(p, 'list_attach', x, y, inner)
        combo(p, 'list_states', x, y + 56, inner)
        for tag, words, prefix, top, axes in (('cap_pos', 'st_dev_offset', '', y + 120, 'xyz'), ('cap_angle', 'st_dev_turn', 'rot_', y + 242, 'xyz'),
                                              ('cap_size', 'st_dev_size', 'size_', y, 'xy')):
            p.head(tag, x, top, inner, 30, words, size=22)
            for i, axis in enumerate(axes):
                p.text('cap_%s%s' % (prefix, axis), x + i * (part + 12), top + 34, 20, 44, axis.upper(), size=19, color='text_dim')
                field(p, 'fld_%s%s' % (prefix, axis), x + i * (part + 12) + 24, top + 34, part - 24, max_symb_count=16)
        p.button('btn_attach', x, y + 376, inner, 'st_dev_attach', h=48, style='button_primary')
        p.button('btn_save', x, y + 376, inner, 'st_dev_save', h=48, style='button_primary')
        p.comment("The original's")
        p.leaf('list_frame', POST, POST, 12, 12)
        combo(p, 'list_weapons', x, y, inner)


def developer(p):
    with p.aired():
        whole(p)
    with p.node('wnd_attach_editor'):
        in_hands(p)
    x, w = p.W - 400 - (AIR - POST), 400
    with p.window('anim_frame', w, HIGH, 'st_dev_effects', x=x, y=AIR - POST, title_h=62, title_tag='auto_static'):
        pass
    rows(p, 'anim_list', x + POST, AIR - POST + TOP + 2, w - 2 * POST - 4, DEEP - 6, 44)

    p.comment("The original's")
    with p.node('msg_wnd'):
        p.leaf('background', AIR, 80, p.W - 2 * AIR, 60, shape='panel')
        p.text('text', 0, 0, p.W - 2 * AIR, 40, align='c')


def whole(p):
    left = p.W - POST - PAGE_W - 2 * POST
    page = left + 2 * POST
    wide = left > 700
    with p.window('background', p.W, p.H, x=0, y=0):
        p.plain(POST, POST, p.W - 2 * POST, 62, 'net')
        p.rail(POST, TOP - POST, p.W - 2 * POST)
        p.post(page - POST, TOP, DEEP)

    with p.node('main_dialog'):
        p.leaf('dialog', *p.screen)
        with p.node('tab', page + 56, 28, 760, 48, accelerators=1):
            for i, (tag, words) in enumerate((('spawner', 'st_dev_tab_create'), ('editor', 'st_dev_tab_icons'), ('object', 'st_dev_tab_object'), ('advanced', 'st_dev_tab_more'))):
                p.button('button', i * 190, 0, 190, words, h=48, style='tab', id=tag)
        p.tool('btn_quit', p.W - POST - 52, 24, 'cross', hint='st_pad_back')
        half = PAGE_W / 2
        p.button('btn_anim_onHud', page + 12, TOP + DEEP - 58, half - 28, 'st_dev_effects_over')
        p.button('btn_tp', page + half + 20, TOP + DEEP - 58, half - 32, 'st_dev_to_camera')
        places = [(POST + 20 + (0 if not wide else i * 340), POST + (0 if wide else i * 31), 62 if wide else 31) for i in range(2)]
        for (tag, kind), (x, y, h) in zip((('focus', 'crosshair'), ('near', 'pin')), places):
            p.sign('cap_%s_id' % tag, x, y + (h - 24) / 2, 24, kind, 'text_dim')
        with p.node('form', 0, 0, p.W, TOP):
            for tag, (x, y, h) in zip(('focus', 'near'), places):
                room = 290 if wide else left - 60
                p.head(tag + '_name', x + 36, y, room, h, size=22)
                p.text('txt_' + tag, x + 36, y, room, h, size=19, color='text_dim')

    with p.node('console', POST, TOP, left, DEEP):
        p.bar(0, DEEP - 72, left)
        p.text('ln', 20, 16, left - 40, 32)
        # the script lays it on the screen, not in the console
        field(p, 'input', p.off[0] + POST + 12, p.off[1] + TOP + DEEP - 56, left - 24, max_symb_count=512)

    columns = min(25, int((left - 16) // CELL))
    at = (POST + (left - columns * CELL) / 2, TOP + 14, columns * CELL, 25 * CELL)
    p.leaf('ui_icon_equipment_back', *at, shape='cell_grid')
    p.leaf('ui_icon_equipment', *at, stretch=1)
    p.leaf('square', at[0], at[1], CELL, CELL, shape='cell_selected')

    p.leaf('tab_size', page, TOP, PAGE_W, DEEP)
    # their places are counted from the corner of tab_size
    with p.moved(0, 0):
        for tag, describe in (('tab_spawner', spawner), ('tab_editor', editor), ('tab_object', thing), ('tab_advanced', more)):
            with p.node(tag):
                describe(p)
        with p.node('tab_hud'):
            written(p, 'focus', 24, 14, PAGE_W - 324, 'st_dev_number')
            p.button('btn_focus', PAGE_W - 284, 42, 260, 'st_dev_set', h=44, style='button_primary')


FORM = ('x', 'y', 'z', 'rot_x', 'rot_y', 'rot_z', 'size_x', 'size_y')
layout.write('ui_debug_main.xml', developer, script='ui_debug_main', keeps=[
    'background', 'background:hint_strip', 'main_dialog:dialog', 'main_dialog:btn_quit', 'main_dialog:btn_tp', 'main_dialog:btn_anim_onHud',
    'console', 'console:input', 'console:ln', 'main_dialog:form', 'main_dialog:cap_focus_id', 'main_dialog:form:txt_focus',
    'main_dialog:cap_near_id', 'main_dialog:form:txt_near', 'main_dialog:tab', 'msg_wnd:background', 'msg_wnd:text', 'tab_size',
    'ui_icon_equipment_back', 'ui_icon_equipment', 'square', 'anim_frame', 'anim_list', 'wnd_attach_editor:file_item:main',
    *('tab_spawner:' + n for n in ('list_sections', 'list_frame', 'list', 'check_own_to_actor', 'list_smarts', 'cap_smarts', 'cap_spawn', 'fld_spawn',
                                   'btn_spawn', 'cap_spawn_squad', 'fld_spawn_squad', 'cap_spawn_smart', 'fld_spawn_smart', 'btn_spawn_squad')),
    *('tab_hud:' + n for n in ('cap_focus', 'fld_focus', 'btn_focus')),
    *('tab_object:' + n for n in ('cap_find', 'fld_find', 'btn_find', 'cap_id', 'fld_id', 'cap_section', 'fld_section', 'cap_logic', 'fld_logic',
                                  'cap_filename', 'fld_filename', 'btn_set', 'btn_revert', 'cap_reload', 'fld_reload', 'btn_reload')),
    *('tab_advanced:' + n for n in ('cap_execute_string', 'fld_execute_string', 'btn_execute_string', 'cap_jump_level', 'list_frame', 'list',
                                    'cap_anim', 'anim_frame', 'anim_list')),
    *('tab_editor:' + n for n in ('list_sections', 'list_frame', 'list', 'icon_back', 'icon', 'icon_addon', 'list_addon', 'btn_save')),
    *('tab_editor:%s_%s' % (s, n) for s in ('cap', 'fld') for n in ('w', 'h', 'x', 'y', 'addon_x', 'addon_y')),
    *('wnd_attach_editor:form:' + n for n in ('list_frame', 'btn_attach', 'btn_save', 'cap_pos', 'cap_angle', 'cap_size', 'list_attach',
                                              'list_states', 'list_weapons')),
    *('wnd_attach_editor:form:%s_%s' % (s, n) for s in ('cap', 'fld') for n in FORM)])
