# Copyright (c) 2026 Grizzly
# Released under the MIT licence, see License.txt
"""The debug menu: ui_debug_menu.xml and its pair for the wide screen.

    python tools/ui/debug_menu_layout.py

The window stands at the left, as the bag does: the game goes on beside it. Three panes under the tabs: the categories,
the list, the card of the chosen row. The nodes under main:list are one row, taller and lower; those under main:card are
laid one under another by the source, each as high as it is here, and what a tab does not give takes no room.
"""
import layout
from layout import AIR, CELL, POST, U, num

WIDE = 1300
TOP, DEEP = 90, 848                          # the panes under the head
CATS, CATS_W = POST, 240
LIST, LIST_W = CATS + CATS_W + POST, 576
CARD, CARD_W = LIST + LIST_W + POST, 428
ROW_W = LIST_W - 18


def row(p, tag, h):
    """A row of the list, h without the rule under it."""
    tall = h > 50
    with p.node(tag, 0, 0, ROW_W, h, shape='row', bare=num(18 * U * p.kx)):
        p.leaf('picture', 14, 4, 88, h - 8)
        p.leaf('face', 14, 4, 88, h - 8)
        p.leaf('sign', 44, (h - 28) / 2, 28, 28, kind='box', fill='$text_dim')
        p.text('name', 116, 6 if tall else 0, 300, 24 if tall else h)
        if tall:
            p.text('sec', 116, 30, 300, 22, size=18, color='text_muted')
            p.text('badge', ROW_W - 236, 6, 220, 24, size=19, color='accent', align='r')
            p.text('note', ROW_W - 236, 30, 220, 22, size=18, color='text_muted', align='r')
        p.text('alone', ROW_W - 236, 0, 220, h, color='text_dim', align='r')
        p.leaf('check', ROW_W - 46, (h - 28) / 2, 28, 28, shape='check')
        with p.node('check_on', ROW_W - 46, (h - 28) / 2, 28, 28):
            p.leaf('shape', style='check', fill='$accent')
            p.sign('auto_static', 6, 6, 16, 'check', 'text_dark')
        p.sign('now', ROW_W - 42, (h - 20) / 2, 20, 'check', 'good')
        p.sign('dead', ROW_W - 40, (h - 20) / 2, 20, 'cross', 'negative')
        p.leaf('rule', 16, h, ROW_W - 32, 1.5, shape='rule')


def card(p):
    w = CARD_W - 24
    with p.node('card', CARD, TOP, CARD_W, DEEP, gap=num(8 * U)):
        p.leaf('picture', 12, 12, w, 250, largest=num(230 * U))
        p.leaf('face', 12, 12, w, 480)
        with p.node('place', 12, 12, w, 694, shape='inset', across='260'):
            p.sign('mark', 0, 0, 40, 'pin', 'accent')
        p.head('title', 20, 0, CARD_W - 40, 44, size=30)
        p.head('title_small', 20, 0, CARD_W - 40, 34, size=24)
        for tag, kind in (('weight', 'weight'), ('packs', 'cartridge')):
            with p.node(tag, CARD_W - 130, 0, 110, 44):
                p.sign('auto_static', 0, 11, 22, kind, 'text_dim')
                p.words(align='r')
        p.text('sub', 20, 0, CARD_W - 40, 24, size=18, color='text_muted')
        with p.node('state', 20, 0, CARD_W - 40, 26):
            p.sign('auto_static', 0, 4, 18, 'check', 'good')
            p.words(size=19, color='good', x_=num(26 * U * p.kx))
        with p.node('ammo', 20, 0, CARD_W - 40, 26):
            p.sign('auto_static', 0, 2, 22, 'cartridge', 'text_dim')
            p.words(size=19, x_=num(30 * U * p.kx))
        p.leaf('rule', 20, 0, CARD_W - 40, 1.5, shape='rule')
        with p.node('body', 12, 0, CARD_W - 12, 200, always_show_scroll=0, vert_interval=num(8 * U), right_ident=num(8 * U * p.kx)):
            p.text('words', 0, 0, CARD_W - 40, 24, size=19, color='text_dim', wrap=True)
            with p.node('things', 0, 0, 7 * CELL, CELL, shape='cell_grid'):
                p.text('count', 0, 0, CELL, 22, size=18, align='r')
        p.leaf('foot', 0, 0, CARD_W, layout.BAR, shape='bar')
        for tag, kind, color in (('said', 'check', 'good'), ('refused', 'cross', 'negative')):
            with p.node(tag, 20, 0, CARD_W - 40, 26):
                p.sign('auto_static', 0, 4, 18, kind, color)
                p.words(size=19, color=color, x_=num(26 * U * p.kx))
        for i, tag in enumerate(('choice_a', 'choice_b')):
            p.button(tag, 12 + i * (w / 2 + 1), 0, w / 2 - 1, h=layout.TAB, style='tab')
        p.button('quick', 12, 0, w / 3, h=layout.TAB, style='tab')
        p.button('count_minus', 12, 0, 70, '-', h=44)
        with p.node('count', 90, 0, w - 156, 44, shape='field', num_only=1, max_symb_count=7):
            p.words(align='c')
        p.button('count_plus', 12 + w - 70, 0, 70, '+', h=44)
        p.button('primary', 12, 0, w, h=50, style='button_primary')
        p.button('second', 12, 0, w, accel='ui_action_1')
        p.button('third', 12, 0, w, accel='ui_action_2')


def menu(p):
    with p.window('main', WIDE, p.H - 2 * (AIR - POST), x=AIR - POST, y=AIR - POST):
        p.plain(POST, POST, WIDE - 2 * POST, 62, 'net')
        p.rail(POST, 76, WIDE - 2 * POST)
        p.post(LIST - POST, TOP, DEEP)
        p.post(CARD - POST, TOP, DEEP)

        # As many tabs as the scripts give; they share the row and move along it when they do not fit.
        with p.node('tabs', 64, 28, 1120, 48, accelerators=1, gap=num(2 * U * p.kx), least=num(96 * U * p.kx), inset=num(14 * U * p.kx)):
            p.button('tab', 0, 0, 134, h=48, style='tab')
        p.tool('close', WIDE - POST - 52, 24, 'cross')

        with p.node('cats', CATS, TOP + 12, CATS_W, DEEP - 24, always_show_scroll=0):
            with p.node('cat', 0, 0, CATS_W, layout.ROW, shape='row'):
                p.words(x_=num(20 * U * p.kx))

        with p.node('search', LIST + 12, TOP + 12, LIST_W - 24, layout.FIELD, shape='field', max_symb_count=64):
            p.words(x_=num(44 * U * p.kx))
        p.sign('search_icon', LIST + 24, TOP + 22, 22, 'search', 'text_dim')
        with p.node('search_clear', LIST + LIST_W - 46, TOP + 18, 30, 30, hint='st_dbg_search_clear'):
            p.sign('auto_static', 7, 7, 16, 'cross', 'text_dim')

        with p.node('list', LIST, TOP + 66, LIST_W, DEEP - 80, row_height=num(60 * U), low_height=num(44 * U)):
            row(p, 'row', 58)
            row(p, 'row_low', 42)
            p.leaf('track', LIST_W - 13, 0, layout.SCROLL, DEEP - 80, shape='scroll_track')
            p.leaf('thumb', LIST_W - 13, 0, layout.SCROLL, 40, shape='scroll_thumb')
        p.text('list_status', LIST + 40, TOP + 300, LIST_W - 80, 80, color='text_muted', align='c', wrap=True)
        card(p)


layout.write('ui_debug_menu.xml', menu, keeps=[
    'main', 'main:hint_strip', 'main:tabs', 'main:tabs:tab', 'main:close', 'main:cats', 'main:cats:cat', 'main:search', 'main:search_icon',
    'main:search_clear', 'main:list_status', 'main:list:track', 'main:list:thumb', 'main:card:place:mark', 'main:card:body:words',
    'main:card:body:things:count',
    *('main:list:%s:%s' % (r, n) for r in ('row', 'row_low') for n in ('picture', 'face', 'sign', 'name', 'alone', 'check', 'check_on', 'now', 'dead', 'rule')),
    *('main:list:row:%s' % n for n in ('sec', 'badge', 'note')),
    *('main:card:%s' % n for n in ('picture', 'face', 'title', 'title_small', 'weight', 'packs', 'sub', 'state', 'ammo', 'rule', 'foot', 'said',
                                   'refused', 'choice_a', 'choice_b', 'quick', 'count_minus', 'count', 'count_plus', 'primary', 'second', 'third')),
])
