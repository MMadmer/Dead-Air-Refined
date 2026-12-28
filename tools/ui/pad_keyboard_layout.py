# Copyright (c) 2026 Grizzly
# Released under the MIT licence, see License.txt
"""The keyboard on the screen of a player with a gamepad: ui_pad_keyboard.xml and its pair for the wide screen.

    python tools/ui/pad_keyboard_layout.py

key is the pattern of the forty eight letters, step_x and step_y from one to the next; chosen lies over the one in the
focus. The lowest row shows the buttons of the gamepad that do more than write a letter, each sign in its pad_ node.
above: where the keyboard stands while the text is written in the lower half of the screen.
"""
import layout
from layout import POST, U, num

KEY, STEP, EDGE = 62, 68, POST + 22
WIDE = 12 * STEP - 6 + 2 * EDGE
KEYS = POST + 90
HIGH = KEYS + 5 * STEP - 6 + EDGE


def plate(p, tag, x, y, w, words='', lit=False, size=25, sign=None):
    color = 'text' if lit else 'text_dim'
    with p.node(tag, x, y, w, KEY):
        p.leaf('shape', style='tool_button', fill='$button_fill' if lit else None)
        if sign:
            sign(p, w / 2 + 6, 17, color)
        else:
            p.words(words, size, color, align='c')


def chevron(turn):
    def draw(p, x, y, color):
        with p.node('auto_static', x, y, 28, 28):
            p.leaf('shape', kind='chevron', turn=turn, fill='$' + color, border=3)
    return draw


def space(p, x, y, color):
    for at in ((1, 11, 3, 9), (24, 11, 3, 9), (1, 17, 26, 3)):
        with p.node('auto_static', x + at[0], y + at[1], at[2], at[3]):
            p.leaf('shape', kind='box', fill='$' + color)


def check(p, x, y, color):
    p.sign('auto_static', x, y, 28, 'check', color)


def keyboard(p):
    with p.window('board', WIDE, HIGH, y=p.H - HIGH - 96, hints=False, above=num(24 * U)):
        with p.node('field', EDGE, POST + 20, WIDE - 2 * EDGE, 50, shape='field'):
            p.words(size=25, x_=num(16 * U * p.kx))
        with p.node('caret', EDGE + 19, POST + 31, 2, 28):
            p.leaf('shape', kind='box', fill='$accent')
        with p.node('key', EDGE, KEYS, KEY, KEY, step_x=num(STEP * U * p.kx), step_y=num(STEP * U)):
            p.leaf('shape', style='tool_button')
            p.words(size=25, color='text_dim', align='c')
        with p.node('chosen', EDGE, KEYS, KEY, KEY):
            p.leaf('shape', style='tool_button', fill='$button_fill')
            p.words(size=25, align='c')
            p.plain(-5, -5, KEY + 10, KEY + 10, 'focus')

        at = 0
        for name, cells, words, sign in (('shift', 2, '', chevron(2)), ('alphabet', 2, 'st_pad_latin', None), ('space', 4, '', space),
                                         ('erase', 2, '', chevron(1)), ('done', 2, '', check)):
            x, w = EDGE + at * STEP, cells * STEP - 6
            plate(p, name, x, KEYS + 4 * STEP, w, words, size=22, sign=sign)
            if name == 'shift':
                plate(p, 'shift_lit', x, KEYS + 4 * STEP, w, lit=True, sign=sign)
            p.leaf('pad_' + name, x + 14, KEYS + 4 * STEP + 16, 30, 30)
            at += cells


layout.write('ui_pad_keyboard.xml', keyboard, keeps=['board', 'board:key', 'board:chosen'])
