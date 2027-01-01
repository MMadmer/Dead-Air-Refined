# Copyright (c) 2026 Grizzly
# Released under the MIT licence, see License.txt
"""The photo mode: ui_photo.xml and its pair for the wide screen.

    python tools/ui/photo_layout.py

One narrow panel at the left: the picture is beside it. Under its head lies a line of marks, one a page, made by the
source; the node main:rows:row is the one row of them all. The nodes of `frame` only hold the looks of what is drawn over
the picture: its cut edges, the lines of the guides and the mark of the focus.
"""
import layout
from layout import AIR, HEAD, POST, STRIP, U, num

WIDE, ROWS, ROW = 580, 8, 62
PAGES = POST + HEAD + layout.BAR + 12
LIST = PAGES + 6 + 14
DEEP = LIST + ROWS * ROW + 10 + POST + STRIP + layout.BAR
INNER = WIDE - 2 * POST
LEFT, RIGHT = 1, 3    # the turns of a chevron


def arrow(p, tag, x, y, size, turn):
    with p.node(tag, x, y, size, size):
        p.leaf('shape', kind='chevron', fill='$text_dim', border=2.4, turn=turn)


def photo(p):
    with p.node('frame'):
        p.leaf('bar', fill='#000000FF')
        p.leaf('line', height=num(1.5 * U), fill='$text#73')
        p.leaf('mark', height=num(44 * U), fill='#00000000', line='$text', border=num(2 * U))

    with p.window('main', WIDE, DEEP, title='', x=AIR, y=(p.H - DEEP) / 2, hints=True):
        arrow(p, 'back', WIDE - POST - 84, POST + (HEAD - 20) / 2, 20, LEFT)
        arrow(p, 'on', WIDE - POST - 42, POST + (HEAD - 20) / 2, 20, RIGHT)
        p.sign('clock', WIDE - POST - 290, POST + (HEAD - 20) / 2, 20, 'clock', 'text_dim')
        p.text('pace', WIDE - POST - 262, POST, 164, HEAD, size=19, color='text_dim')

        with p.node('pages', POST + 20, PAGES, INNER - 40, 6, gap=num(6 * U * p.kx)):
            p.leaf('mark', 0, 0, 20, 6, fill='$tick_off')

        with p.node('rows', POST, LIST, INNER, ROWS * ROW, row_height=num(ROW * U)):
            with p.node('row', 0, 0, INNER, ROW - 2, shape='row'):
                p.text('name', 20, 0, 250, ROW - 2, size=20)
                p.text('words', INNER - 130, 0, 110, ROW - 2, size=20, color='accent', align='r')
                p.leaf('scale', 270, (ROW - 2 - 12) / 2, INNER - 130 - 270 - 4, 12, shape='slider')
                arrow(p, 'less', 264, (ROW - 2 - 18) / 2, 18, LEFT)
                p.text('choice', 290, 0, INNER - 290 - 46, ROW - 2, size=20, color='accent', align='c')
                arrow(p, 'more', INNER - 38, (ROW - 2 - 18) / 2, 18, RIGHT)
        p.text('notice', POST, DEEP - POST - STRIP - layout.BAR - 46, INNER, 40, text='st_photo_saved', size=19, color='good', align='c')


layout.write('ui_photo.xml', photo, keeps=['frame:bar', 'frame:line', 'frame:mark', 'main', 'main:caption', 'main:hint_strip', 'main:back',
                                           'main:on', 'main:clock', 'main:pace', 'main:notice', 'main:pages', 'main:pages:mark', 'main:rows',
                                           *('main:rows:row:%s' % part for part in ('name', 'words', 'choice', 'scale', 'less', 'more'))])
