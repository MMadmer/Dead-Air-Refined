# Writes the window ui_mutant_loot.script opens over a carcass, for 4:3 and 16:9 (configs\ui\ui_mutant_loot.xml).
#
#   python tools\ui\mutant_loot_layout.py
import layout
from layout import BAR, POST, STRIP, U

W = 1000
PICTURE, CELL, FOOT = 441, 210, 88
INNER = W - 2 * POST
ROW = 34                         # of the rows of words a script of a mod makes


def lengths(**px):
    """Attributes the window reads as lengths in units of height."""
    return {name: layout.num(v * U) for name, v in px.items()}


def parts(p, tag, room, y, cols, rows):
    """The parts side by side: what the focus is on is lit, what is marked for the knife has a mark of its own."""
    wide = INNER / cols
    with p.node(tag, room.x, y, INNER + 4 / (U * p.kx), CELL * rows, **lengths(item_height=CELL), columns=cols, can_select=1,
                always_show_scroll=0, scroll_profile='thin'):
        p.leaf('font', **p.font(21, False), color='$text')
        with p.node('item'):
            with p.node('shape', style='cell'):
                p.leaf('highlight', fill='$accent#21', frame='$text')
                p.leaf('checked', fill='$accent#21')
    # the steel between them, under the list
    with p.node(tag + '_steel', room.x, y, INNER, CELL * rows):
        for i in range(1, cols):
            p.plain(wide * i - BAR / 2, 0, BAR, CELL * rows, 'post')
        for i in range(1, rows):
            p.bar(0, CELL * i - BAR / 2, INNER)


def window(p, tag, picture, rows):
    high = 2 * POST + STRIP + BAR + CELL * rows + BAR + FOOT + (PICTURE + BAR if picture else 0)
    with p.window(tag, W, high) as room:
        y = room.y
        if picture:
            p.leaf('image', room.x, y, INNER, PICTURE, stretch=1)
            p.bar(room.x, y + PICTURE, INNER)
            y += PICTURE + BAR
        parts(p, 'list', room, y, 4, rows)
        if rows == 1:
            parts(p, 'list_five', room, y, 5, 1)
        p.bar(room.x, y + CELL * rows, INNER)
        y += CELL * rows + BAR + 14
        p.button('btn_ok', room.x + 14, y, INNER - 294, 'st_mutant_loot_take', h=60, accel='ui_action_1')
        p.button('btn_ok_all', room.x + INNER - 262, y, 248, 'ui_st_take_all', h=60, style='button_primary', accel='ui_action_2')
        if tag == 'form':
            words_of_mods(p, room)


def words_of_mods(p, room):
    """What a script of a mod asks for besides; the game's own shows none of it."""
    p.head('caption', room.x + 22, room.y + 14, 500, 40, 'st_mutant_loot_caption', 32)
    p.text('hint', room.x + 22, room.y + 62, 500, 120, 'st_mutant_loot_hint', 20, 'text_dim', valign='t', wrap=True)
    for tag in ('image_frame', 'list_frame', 'preview_frame'):
        with p.node(tag, room.x, room.y, 0, 0):
            pass
    p.leaf('icon', room.x + INNER - 260, room.y + 20, 240, 160, stretch=1)
    p.text('icon_name', room.x + INNER - 260, room.y + 186, 240, 50, size=20, align='c', wrap=True)
    p.button('btn_cancel', room.x + INNER - 262, room.y + PICTURE - 70, 248, 'ui_inv_cancel', h=56)


def cell(p, tag, cols):
    wide = INNER / cols
    with p.node(tag, 0, 0, wide, CELL):
        p.leaf('picture', 0, 10, wide, 142, **lengths(cell=138))
        with p.node('count', wide - 14 - 26, 122, 26, 24):
            p.leaf('shape', style='badge')
            p.words('', 20, 'text', 'c')
        with p.node('check', 14, 14, 26, 26):
            p.leaf('shape', style='sys_check')
        with p.node('check_mark', 14, 14, 26, 26):
            p.leaf('shape', style='sys_check_mark')
        p.text('name', 8, 152, wide - 16, 50, size=20, align='c', wrap=True)


def loot(p):
    with p.node('loot'):
        with p.node('shade', 0, 0, p.W, p.H, shape='sys_shade'):
            pass
        window(p, 'form', True, 1)
        window(p, 'form_rows', True, 2)
        window(p, 'form_bare', False, 1)
        window(p, 'form_bare_rows', False, 2)
        cell(p, 'cell', 4)
        cell(p, 'cell_five', 5)
        # a row of words, for a script of a mod
        with p.node('file_item'):
            p.leaf('main', 0, 0, INNER, ROW)
            p.leaf('fn', 0, 0, INNER - 80, ROW)
            p.leaf('fd', 0, 0, 70, ROW)
            with p.node('mark', 0, 0, INNER, ROW):
                p.leaf('shape', fill='$accent_soft')
            with p.node('mark_bar', 0, 3, 4, ROW - 6):
                p.leaf('shape', fill='$accent')


FORM = 'image_frame image caption hint list_frame list list:font list:item preview_frame icon icon_name btn_cancel btn_ok btn_ok_all'
ROWS = 'main fn fd mark mark_bar'


def main():
    keeps = ['loot:shade', 'loot:form'] + ['loot:form:' + n for n in FORM.split()] + ['loot:file_item:' + n for n in ROWS.split()]
    layout.write('ui_mutant_loot.xml', loot, keeps)


if __name__ == '__main__':
    main()
