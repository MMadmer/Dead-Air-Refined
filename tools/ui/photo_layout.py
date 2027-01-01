# Copyright (c) 2026 Grizzly
# Released under the MIT licence, see License.txt
"""The photo mode: ui_photo.xml and its pair for the wide screen.

    python tools/ui/photo_layout.py

The panel stands at the lower right corner: the tabs of the pages, and under them the rows of the chosen one, five in sight
and a scroll bar for the rest. What the mode does stands under it, what flies the camera and leads the panel at the left;
both lie on nothing. The node main:rows:row is the one row of them all, main:tabs:tab the one tab: the source makes as many as
there are. The nodes of `frame` only hold the looks of what is drawn over the picture: its cut edges, the lines of the guides
and the mark of the focus.
"""
import layout
from layout import AIR, POST, SCROLL, STRIP, TAB, U, num

WIDE, ROWS, ROW = 820, 5, 56
SIGN = 44            # the key that turns the tabs, at each end of them
LIST = TAB + 12
DEEP = LIST + ROWS * ROW + 8
NAME, VALUE, SCALE = 24, 300, 430
END = WIDE - SCROLL - 34
LEFT, RIGHT = 1, 3    # the turns of a chevron


def arrow(p, tag, x, y, size, turn):
    with p.node(tag, x, y, size, size):
        p.leaf('shape', kind='chevron', fill='$text_dim', border=2.4, turn=turn)


def photo(p):
    with p.node('frame'):
        p.leaf('bar', fill='#000000FF')
        p.leaf('line', height=num(1.5 * U), fill='$text#73')
        p.leaf('mark', height=num(44 * U), fill='#00000000', line='$text', border=num(2 * U))

    foot = p.H - AIR - STRIP
    with p.node('main', p.W - AIR - WIDE, foot - POST - DEEP, WIDE, DEEP):
        p.pane(0, 0, WIDE, DEEP)
        p.leaf('before', 10, 0, SIGN - 10, TAB, sign=num(26 * U), shade=0)
        with p.node('tabs', SIGN, 0, WIDE - 2 * SIGN, TAB, gap=num(2 * U * p.kx)):
            p.button('tab', 0, 0, 90, h=TAB, style='tab', size=19)
        p.leaf('after', WIDE - SIGN + 8, 0, SIGN - 10, TAB, sign=num(26 * U), shade=0)

        with p.node('rows', 0, LIST, WIDE - SCROLL - 12, ROWS * ROW, row_height=num(ROW * U)):
            high = ROW - 2
            with p.node('row', 0, 0, WIDE - SCROLL - 12, high, shape='row'):
                p.text('name', NAME, 0, VALUE - NAME, high, size=20)
                p.text('words', VALUE, 0, SCALE - VALUE - 24, high, size=20, color='accent', align='r')
                p.leaf('scale', SCALE, (high - 12) / 2, END - SCALE, 12, shape='slider')
                arrow(p, 'less', SCALE - 2, (high - 18) / 2, 18, LEFT)
                p.text('choice', SCALE + 26, 0, END - SCALE - 52, high, size=20, color='accent', align='c')
                arrow(p, 'more', END - 18, (high - 18) / 2, 18, RIGHT)
        p.leaf('track', WIDE - SCROLL - 6, LIST, SCROLL, ROWS * ROW, shape='scroll_track')
        p.leaf('thumb', WIDE - SCROLL - 6, LIST, SCROLL, 40, shape='scroll_thumb')

    p.leaf('hint_strip', p.W - AIR - WIDE - 200, foot, WIDE + 200, STRIP)
    p.leaf('keys', AIR + 6, foot + STRIP - 6 * 38, 420, 6 * 38, line=num(38 * U), sign=num(28 * U))
    p.head('notice', (p.W - 700) / 2, AIR + 40, 700, 60, 'st_photo_saved', size=31, align='c')


layout.write('ui_photo.xml', photo, keeps=['frame:bar', 'frame:line', 'frame:mark', 'main', 'main:before', 'main:tabs', 'main:tabs:tab',
                                           'main:after', 'main:track', 'main:thumb', 'main:rows', 'hint_strip', 'keys', 'notice',
                                           *('main:rows:row:%s' % part for part in ('name', 'words', 'choice', 'scale', 'less', 'more'))])
