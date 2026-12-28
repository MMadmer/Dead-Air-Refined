# Copyright (c) 2026 Grizzly
# Released under the MIT licence, see License.txt
"""The code lock: ui_numpad_wnd.xml and its pair for the wide screen.

    python tools/ui/numpad_layout.py

The nodes stand at the root, as in the layout of the original: a script of a mod that places the window itself finds them
where it looks. main is the place of the window; the steel, the display and the strip of hints lie in background.
"""
import layout
from layout import BAR, POST, STRIP

WIDE, KEY, DISPLAY = 600, 116, 130
INNER = WIDE - 2 * POST
KEY_W = (INNER - 2 * BAR) / 3
KEYS = POST + DISPLAY + POST
END = KEYS + 4 * KEY + 3 * BAR
HIGH = END + POST + 76 + BAR + STRIP + POST
ROWS = (('7', '8', '9'), ('4', '5', '6'), ('1', '2', '3'), ('0', 'c', 'backspase'))


def lock(p):
    p.leaf('main', (p.W - WIDE) / 2, (p.H - HIGH) / 2, WIDE, HIGH)
    with p.window('background', WIDE, HIGH, x=0, y=0):
        p.plain(POST, POST, INNER, DISPLAY, 'screen')
        p.rail(POST, KEYS - POST, INNER)
        for i in (1, 2):
            p.plain(POST + i * (KEY_W + BAR) - BAR, KEYS, BAR, END - KEYS, 'post')
        for j in (1, 2, 3):
            p.bar(POST, KEYS + j * (KEY + BAR) - BAR, INNER)
        p.rail(POST, END, INNER)
    p.head('edit_box', POST + 24, POST, INNER - 48, DISPLAY, size=70, color='screen_ink', align='r')
    p.head('refusal', POST + 24, POST, INNER - 48, DISPLAY, 'st_lock_refused', size=40, color='bad', align='r')

    for j, line in enumerate(ROWS):
        for i, key in enumerate(line):
            place = (POST + i * (KEY_W + BAR) + 6, KEYS + j * (KEY + BAR) + 6, KEY_W - 12)
            if key != 'backspase':
                p.button('btn_' + key, *place, key.upper(), h=KEY - 12, size=70)
                continue
            with p.node('btn_backspase', *place, KEY - 12, hint='st_lock_erase', accel='ui_action_1'):
                p.leaf('shape', style='button')
                with p.node('auto_static', (KEY_W - 12 - 30) / 2, (KEY - 12 - 30) / 2, 30, 30):
                    p.leaf('shape', kind='chevron', turn=1, fill='$text', border=3)
    p.button('btn_enter', POST + 10, END + POST + 10, INNER - 20 - 66, 'st_lock_enter', h=56, style='button_primary', accel='gpSTART')
    p.tool('btn_cancel', POST + 10 + INNER - 20 - 56, END + POST + 10, 'cross', size=56, hint='st_pad_back')


layout.write('ui_numpad_wnd.xml', lock, script='ui_numpad', keeps=['main', 'background', 'background:hint_strip', 'edit_box', 'refusal', 'btn_enter', 'btn_cancel'] +
             ['btn_' + key for line in ROWS for key in line])
