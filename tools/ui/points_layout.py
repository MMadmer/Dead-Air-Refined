# Copyright (c) 2026 Grizzly
# Released under the MIT licence, see License.txt
"""The points of a level, a window of the makers: ui_ami_position.xml and its pair for the wide screen.

    python tools/ui/points_layout.py

The nodes stand at the root under the names of the original. The script puts the fields of the chosen kind one under another:
the first line and the step between lines are those of sect_box and name_box. The nodes under "the original's" are not used by
the script that ships; a script of a mod written for the original finds them there.
"""
import layout
from layout import BAR, POST, STRIP, U, num

WIDE, HIGH = 1400, 774
TOP, END = POST + layout.HEAD + BAR, HIGH - POST - STRIP - BAR
KINDS, FIELDS = 300, 844
MID, MID_W = KINDS + BAR + 24, FIELDS - KINDS - BAR - 48
SIDE, SIDE_W = FIELDS + BAR, WIDE - POST - FIELDS - BAR
INFO = TOP + 22 + 6 * 52 + 6
LIST = TOP + 58


def points(p):
    with p.window('background', WIDE, HIGH, 'st_points', title_tag='auto_static'):
        p.plain(KINDS, TOP, BAR, END - TOP, 'post')
        p.plain(FIELDS, TOP, BAR, END - TOP, 'post')
        p.rule(KINDS + BAR, INFO, FIELDS - KINDS - BAR)
        p.rule(SIDE, TOP + 46, SIDE_W)
    ox, oy = (p.W - WIDE) / 2, (p.H - HIGH) / 2

    def rows(tag, x, y, w, h, step):
        with p.node(tag, ox + x, oy + y, w, h, item_height=num(step * U), always_show_scroll=0, scroll_profile='thin'):
            p.leaf('font', **p.font(19, False), color='$text')
            p.leaf('item', shape='row')

    def field(name, line, words, x=134, w=MID_W - 134, at=0, cap=130, **attrs):
        y = oy + TOP + 22 + line * 52
        p.text(name + '_cap', ox + MID + at, y, cap, 42, words, size=19, color='text_dim')
        with p.node(name + '_box', ox + MID + at + x, y, w, 42, shape='field', **{'max_symb_count': 128, **attrs}):
            p.words(size=19, x_=num(12 * U * p.kx))

    p.tool('btn_q', ox + WIDE - POST - 50, oy + POST + 8, 'cross', hint='st_pad_back')
    rows('edit_box', POST, TOP, KINDS - POST, END - TOP, (END - TOP) / 13)

    field('sect', 0, 'st_points_section')
    field('name', 1, 'st_points_name')
    field('visual', 2, 'st_points_model')
    field('script', 2, 'st_points_logic')
    field('profile', 3, 'st_points_profile')
    field('health', 3, 'st_points_health')
    field('rad_shape', 3, 'st_points_radius')
    field('mass', 3, 'st_points_mass')
    p.text('offset_cap', ox + MID, oy + TOP + 22 + 4 * 52, 130, 42, 'st_points_offset', size=19, color='text_dim')
    part = (MID_W - 134 - 98) / 3
    for i, axis in enumerate('xyz'):
        field('d' + axis, 4, axis.upper(), x=22, w=part - 4, at=134 + i * (part + 40), cap=20, max_symb_count=12)
    p.text('caption_cucle_num', ox + MID, oy + TOP + 22 + 5 * 52, 130, 42, 'st_points_count', size=19, color='text_dim')
    with p.node('cucle_num', ox + MID + 134, oy + TOP + 22 + 5 * 52, 110, 42, shape='field', num_only=1, max_symb_count=3, min=1, max=999):
        p.words('1', size=19, x_=num(12 * U * p.kx))
    p.button('btn_read_visual', ox + MID + 260, oy + TOP + 22 + 5 * 52, MID_W - 260, 'st_points_read', h=42)

    for i, (tag, words) in enumerate((('pos', 'st_points_position'), ('dir', 'st_points_direction'), ('level', 'st_points_level'),
                                      ('gd', 'st_points_game_vertex'), ('ld', 'st_points_level_vertex'))):
        y = oy + INFO + 26 + i * 32
        p.text(tag + '_cap', ox + MID, y, 180, 28, words, size=19, color='text_dim')
        p.text(tag + 'db_cap', ox + MID + 180, y, MID_W - 180, 28, size=19, align='r')
    with p.node('trouble', ox + MID, oy + INFO + 78, MID_W, 34):
        p.sign('auto_static', 0, 4, 26, 'cross', 'negative')
        p.words('st_points_no_game', 26, stencil=True, x_=num(44 * U * p.kx))
    p.button('btn_s', ox + MID, oy + END - 66, MID_W, 'st_points_save', h=50, style='button_primary')

    with p.node('tab', ox + SIDE + 56, oy + TOP, SIDE_W - 112, 46, accelerators=1):
        half = (SIDE_W - 112) / 2
        for i, (tag, words) in enumerate((('sections', 'st_points_sections'), ('models', 'st_points_models'))):
            p.button('button', i * half, 0, half, words, style='tab', id=tag)
    rows('help_sect', SIDE + 8, LIST, SIDE_W - 14, END - LIST - 6, 41)
    rows('table_visual', SIDE + 8, LIST, SIDE_W - 14, END - LIST - 6, 41)
    p.leaf('preset_rule', ox + SIDE, oy + END - 152, SIDE_W, BAR, shape='bar')
    with p.node('preset', ox + SIDE + 24, oy + END - 132, SIDE_W / 2 - 24, 31):
        with p.node('key', 0, 1, 38, 28, shape='key_chip'):
            p.words(size=18, align='c')
        p.text('words', 50, 0, SIDE_W / 2 - 74, 30, size=19, color='text_dim')

    p.comment("The original's")
    for i, tag in enumerate(('caption1', 'caption2', 'caption3', 'caption_section', 'caption_vis')):
        p.leaf(tag, ox + POST, oy + POST, 12, 12)
    p.leaf('btn_t', ox + POST, oy + POST, 12, 12)
    field('money', 3, 'st_points_money')
    third = (SIDE_W - 32) / 3
    for i, (tag, words) in enumerate((('btn_copy_sec', 'st_points_section'), ('btn_copy_name', 'st_points_name'), ('btn_copy_visual', 'st_points_model'))):
        p.button(tag, ox + SIDE + 8 + i * (third + 8), oy + END - 60, third, words)


FIELD_NAMES = ('sect', 'name', 'money', 'profile', 'script', 'visual', 'health', 'rad_shape', 'mass', 'dx', 'dy', 'dz')
layout.write('ui_ami_position.xml', points, script='ui_ami_position', keeps=[
    'background', 'background:hint_strip', 'edit_box', 'help_sect', 'table_visual', 'cucle_num', 'caption_cucle_num', 'trouble', 'preset',
    'btn_q', 'btn_s', 'btn_t', 'btn_copy_sec', 'btn_copy_name', 'btn_copy_visual', 'btn_read_visual', 'caption1', 'caption2', 'caption3',
    'caption_section', 'caption_vis', *('%s_%s' % (f, s) for f in FIELD_NAMES for s in ('cap', 'box')),
    *('%s%s_cap' % (t, d) for t in ('pos', 'dir', 'level', 'gd', 'ld') for d in ('', 'db'))])
