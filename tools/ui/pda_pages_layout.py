# The pages of the PDA beside the map: the ranks, the relations, the contacts, the encyclopaedia and the messages.
#
#   python tools\ui\pda_pages_layout.py
#
# What a page is laid on (main_wnd) is counted from the corner of the glass, everything else from the corner of the
# page.
import layout
from layout import BAR, POST, SCROLL, U
from pda_layout import chosen_row, page

INK, DIM = 'screen_ink', 'screen_dim'
LINE = 52    # the choices over a list


def rows(p, tag, x, y, w, h, row, columns=1, margin=SCROLL + 4, gap=0):
    """A list whose rows are windows only while they are seen (CUIRows). Returns the width of a row."""
    with p.node(tag, x, y, w, h, columns=columns, row_height=layout.num(row * U), gap=layout.num(gap * U),
                margin=layout.num(margin * U * p.kx), bar_width=layout.num(SCROLL * U)):
        p.leaf('track', shape='scroll_track')
        p.leaf('thumb', shape='scroll_thumb')
    return (w - margin) / columns


def mark(p, tag, x, y, size, kind, color=DIM, **attrs):
    """A sign the sources colour: its shape stands in the node itself."""
    border = 2 if kind in ('check', 'cross', 'chevron') else None
    p.leaf(tag, x, y, size, size, kind=kind, fill='$' + color, border=border, **attrs)


def picture(p, tag, x, y, w, h, alpha=None):
    with p.node(tag, x, y, w, h, stretch=1):
        if alpha:
            p.leaf('texture', a=alpha)


def photo(p, tag, x, y, w, h):
    """A picture of somebody or something, under the lines of the device."""
    with p.node(tag, x, y, w, h, stretch=1):
        p.plain(0, 0, w, h, 'portrait_frame')


def patch(p, x, y, size, attitude=18):
    """The sign of a faction and how it stands to the player, on its corner."""
    picture(p, 'faction', x, y, size, size)
    if attitude:
        p.leaf('attitude', x + size - attitude + 2, y + size - attitude + 2, attitude, attitude)


def upright(p, x, y, h):
    """The thin steel between two columns."""
    p.plain(x, y, BAR, h, 'bar')


def face(h):
    """The width of a portrait."""
    return round(h * 123 / 87)


def hint(p, tag='hint_wnd', w=330):
    with p.node(tag, 0, 0, w, 100):
        p.leaf('background', 0, 0, w, 100, shape='tooltip')
        p.text('text', 18, 15, w - 36, 66, size=20, wrap=True, color=INK)


def arrow(p, tag, x, y, size, turn, color='text'):
    p.leaf(tag, x, y, size, size, kind='chevron', fill='$' + color, border=2, turn=turn)


LEFT, RIGHT = 1, 3    # the turns of a chevron


# ---- the ranks

TOP = 266
# By the numbers of pda.get_stat: the sign and the place, down the columns; the 17th heads the old list of skills.
DEEDS = (('clock', 0), ('burst', 1), ('check', 3), ('claw', 4), ('crosshair', 5), ('impact', 10), ('stash', 9),
         ('psi', 2), ('scales', 12), ('bolt', 13), ('gem', 8), ('medkit', 6), ('exit', 15), ('lock', 7), ('paw', 11),
         ('pistol', 16), None, ('pin', 14))
LONG = {0: 140, 15: 0}    # the room for the name where the value may be long; none: the sign alone names it


def ranked(p, w, h):
    """What stands in a row of the rating."""
    size = 44
    p.leaf('shape', style='list_row_marks')
    p.text('place', 0, 0, 48, h, size=21, align='r', color=DIM)
    picture(p, 'faction', 68, (h - size) / 2, size, size)
    p.text('name', 88 + size, 0, w - 88 - size - 140, h, size=21, color=INK)
    p.head('points', w - 160, 0, 136, h, size=22, align='r', color=INK)


def ranking(p):
    left, top, w, h = page(p)
    side = 294 if p.wide else 250                   # the face of the player
    rate = 740 if p.wide else 620
    down = TOP + POST
    room = h - down
    mine = w - rate - POST
    a = side + 30
    with p.node('main_wnd', left, top, w, h):
        p.plain(0, 0, a, TOP, 'net')
        upright(p, a, 0, TOP)
        p.rail(0, TOP, w)
        p.post(mine, down, room)

    high = min(round(side * 87 / 123), TOP - 80)
    with p.node('player'):
        photo(p, 'portrait', 14, 12, side, high)
        patch(p, 14, high + 20, 50, 0)
        p.head('name', 76, high + 16, a - 130, 32, size=26, color=INK)
        p.text('rank', 76, high + 46, a - 130, 28, size=20, color=DIM)
        mark(p, 'hand', a - 50, high + 26, 36, 'hand')

    columns = 3
    step, wide = (TOP - 12) / 6, (w - a - BAR - 12) / columns
    with p.node('stat_info'):
        p.leaf('value', color='$' + INK)
        places = [(0, 0, 4) if deed is None else
                  (a + BAR + 12 + deed[1] // 6 * wide, 6 + deed[1] % 6 * step, wide - 34) for deed in DEEDS]
        for i, (deed, (x, y, across)) in enumerate(zip(DEEDS, places)):
            with p.node('stat', x + 44, y, across, step):
                if deed:
                    p.sign('auto_static', -44, (step - 26) / 2, 26, deed[0], DIM)
                    if LONG.get(i, across):
                        p.words('st_pda_deed_%d' % (i + 1), 20, DIM)
        for i, (deed, (x, y, across)) in enumerate(zip(DEEDS, places)):
            name = min(LONG.get(i, across - 130), across - 1)
            p.text('stat_value', x + name, y, across - name, step, size=21, align='r', color=INK)

    p.leaf('achievements_background', 0, down, mine, room)
    cols, step = (2 if p.wide else 1), (room - 8) / 4
    wide = rows(p, 'achievements_wnd', 4, down + 4, mine - 8, room - 8, step, cols)
    size = round(step) - 24
    with p.node('achievements_itm', 0, 0, wide, step, shape='list_row_marks'):
        photo(p, 'icon', 12, 12, size, size)
        p.text('name', size + 32, 12, wide - size - 44, 28, size=22, color=INK)
        p.text('gives', size + 32, 46, wide - size - 44, step - 54, size=20, color=DIM, wrap=True)
        hint(p)

    low = 64
    x, y = mine + POST, h - low
    p.leaf('coc_ranking_background', x, down, rate, room)
    step = (y - down - BAR - 8) / 9
    wide = rows(p, 'coc_ranking_wnd', x + 6, down + 4, rate - 10, 9 * step, step)
    with p.node('coc_ranking_itm', 0, 0, wide, step):
        ranked(p, wide, step)
        hint(p)
    with p.node('coc_ranking_wnd_actor', x, y - BAR, rate, low + BAR, shape='card'):
        p.bar(0, 0, rate)
    with p.node('coc_ranking_itm_actor', 6, BAR + 4, wide, low - 8):
        ranked(p, wide, low - 8)
    rank_card(p)


def rank_card(p):
    """What is known of somebody of the rating: a sheet beside his row."""
    w, h, size = 640, 300, 56
    fw, at = 226, 266
    with p.node('rank_card', 0, 0, w, h, shape='tooltip'):
        photo(p, 'portrait', 16, 18, fw, round(fw * 87 / 123))
        p.head('name', at, 14, w - at - 20, 40, size=30, color=INK)
        patch(p, at, 66, size)
        p.text('rank', at + size + 20, 66, 200, size, size=22, color=INK)
        mark(p, 'hand', w - 62, 74, 40, 'hand')
        mark(p, 'pin', at, 146, 26, 'pin')
        p.text('level', at + 36, 144, 190, 30, size=21, color=INK)
        p.text('seen', w - 144, 144, 120, 30, size=20, align='r', color=DIM)
        p.rule(16, 196, w - 32)
        signs = (('stalkers', 'crosshair'), ('mutants', 'claw'), ('artefacts', 'gem'), ('sold', 'scales'))
        counts(p, 16, 210, w - 32, signs, 34, 28)


def counts(p, x, y, w, what, size, letters):
    """Numbers under their signs."""
    each = w / len(what)
    for i, (tag, sign) in enumerate(what):
        p.sign('auto_static', x + i * each + (each - size) / 2, y, size, sign, DIM)
        p.head(tag, x + i * each, y + size + 4, each, letters + 6, size=letters, align='c', color=INK)


# ---- the relations

HEADS, CARD = 48, 172
COMPANIONS = HEADS + BAR + 3 + CARD + 3


def relations(p):
    left, top, w, h = page(p)
    table = h - COMPANIONS - POST
    head = 74
    a, b = (300, 170) if p.wide else (250, 140)     # the names, the player's own column
    first = a + b + 3 * BAR
    y = head + BAR + 3
    row = (table - y - 4) / 9
    with p.node('main_wnd', left, top, w, h):
        p.rail(0, table, w)
    p.leaf('frame', 0, 0, w, head, shape='net')
    with p.node('center_background', 0, head, w, table - head):
        p.bar(0, 0, w)
        upright(p, a, -head, table)
        upright(p, a + BAR + b, -head, table)

    flag(p, 'btn_to_text', 16, 0, a - 20, head, 'st_pda_display_values', 22 if p.wide else 20)
    with p.node('tab', 0, 0, w, table, first=layout.num((first - 5) * U * p.kx)):
        p.leaf('caption', 0, 0, 4, 4)
        photo(p, 'portrait', a + BAR + (b - 88) / 2, 6, 88, 62)
        picture(p, 'faction', 0, 10, 54, 54)
        p.leaf('cell', 0, 0, 90, row)
        rows(p, 'list', 5, y, w - 10, 9 * row, row, margin=0)
        with p.node('row', 0, 0, w - 10, row, shape='list_row_marks'):
            picture(p, 'sign', 11, (row - 46) / 2, 46, 46)
            p.head('name', 73, 0, a - 80, row, size=24, color=INK)
            p.head('player', a + BAR - 5, 0, b, row, size=26, align='c', color=INK)
            picture(p, 'self', 0, 0, 38, 38, 71)
            p.leaf('cell_sign', 0, 0, 26, 26)
            p.text('cell', 0, 0, 90, 30, size=21, align='c', color=DIM)

    down = table + POST
    p.leaf('companion_frame', 0, down, w, HEADS, shape='net')
    with p.node('companion_background', 0, down, w, HEADS + BAR):
        p.bar(0, HEADS, w)
        p.head('auto_static', 20, 0, 300, HEADS, 'pda_companions_header', 25, color=INK)
    p.button('btn_all', w / 2 - 130, down + 4, 260, 'st_pda_order_to_all', h=HEADS - 8, size=22)
    flag(p, 'auto_check', w - 230, down, 210, HEADS, 'pda_companions_auto')
    rows(p, 'companion_wnd', 6, down + HEADS + BAR + 3, w - 12, CARD, CARD, 3, margin=0, gap=4)
    companion_card(p)
    wide = (w - 12) / 3 - 4
    companion_sheet(p, wide)
    orders(p, wide)
    hint(p)


def flag(p, tag, x, y, w, h, words, size=22):
    """A choice in the middle of its line."""
    p.check(tag, x, y + (h - layout.CHECK) / 2, w, words, size)


def companion_card(p):
    """A card takes the room there is; this is the least it needs."""
    w = 440 if p.wide else 330
    with p.node('companion_item', 0, 0, w, CARD, shape='list_row_marks'):
        if p.wide:
            fw = face(CARD - 20)
            at, sign = fw + 28, 44
            photo(p, 'portrait', 10, 10, fw, CARD - 20)
            patch(p, at, 46, sign)
            p.text('rank', at + 60, 46, w - at - 80, sign, size=19, color=DIM)
            feet, heart = CARD - 70, CARD - 38
        else:
            fw = 150
            fh = round(fw * 87 / 123)
            at = fw + 24
            photo(p, 'portrait', 10, 10, fw, fh)
            patch(p, 10, fh + 18, 40)
            feet, heart = 60, 104
        p.head('name', at, 8, w - at - 60, 32, size=26 if p.wide else 24, color=INK)
        mark(p, 'leader', w - 42, 12, 24, 'star', 'warn')
        p.sign('auto_static', at, feet, 24, 'runner', DIM)
        p.text('place', at + 36, feet, w - at - 56, 24, size=20, color=INK)
        mark(p, 'heart', at, heart, 24, 'heart', INK)
        p.leaf('health', at + 36, heart + 1, w - at - 56, 20,
               kind='ticks', fill='$' + INK, line='$tick_off', segment=layout.num(7 * U), gap=layout.num(3 * U))


def companion_sheet(p, w):
    step, sign = 36, 22
    lines = (('move', 'st_mm_pda_movement'), ('combat', 'st_mm_pda_combat'), ('distance', 'st_mm_pda_keep_distance'),
             ('stealth', 'st_mm_pda_stealth'), ('may_go', 'st_mm_pda_dismissable'),
             ('may_travel', 'st_mm_pda_level_travel'))
    h = 116 + len(lines) * step + 100
    with p.node('companion_sheet', 0, 0, w, h, shape='tooltip'):
        beside = 0 if p.wide else 130    # the card has no place for the rank there
        p.head('name', 20, 10, w - 40 - beside, 40, size=28, color=INK)
        if beside:
            p.text('rank', w - 20 - beside, 14, beside, 32, size=20, align='r', color=DIM)
        mark(p, 'pin', 20, 62, 26, 'pin')
        p.text('level', 56, 60, w - 76, 30, size=21, color=INK)
        p.rule(16, 104, w - 32)
        for i, (tag, words) in enumerate(lines):
            y = 112 + i * step
            p.text('auto_static', 20, y, w - 40, step, words, 20, DIM)
            if i < 3:
                p.text(tag, w / 2 - 20, y, w / 2, step, size=20, align='r', color=INK)
            else:
                mark(p, tag, w - 20 - sign, y + (step - sign) / 2, sign, 'check', INK)
        p.rule(16, h - 96, w - 32)
        counts(p, 16, h - 84, w - 32, (('stalkers', 'crosshair'), ('mutants', 'claw'), ('artefacts', 'gem')), 30, 26)


def orders(p, w):
    """A row for every order: the sources repeat it."""
    margin, row = 8, 62
    wide = w - 2 * margin
    value = 270 if p.wide else 230
    at = wide - value - 14
    with p.node('orders', 0, 0, w, 6 * row + 2 * margin):
        p.plain(-11, -8, w + 22, 6 * row + 2 * margin + 22, 'shadow')
        p.plain(0, 0, w, 6 * row + 2 * margin, 'menu')
        with p.node('row', margin, margin, wide, row, shape='list_row_marks'):
            p.text('name', 18, 0, at - 18, row, size=21, color=INK)
            p.text('value', at, 0, value, row, size=21, align='c', color=INK)
            box = at + (value - layout.CHECK) / 2, (row - layout.CHECK) / 2
            p.leaf('check', *box, layout.CHECK, layout.CHECK, fill='$inset', line='$panel_edge', border=1.4)
            p.leaf('mark', box[0] + 4, box[1] + 4, 20, 20, kind='check', fill='$accent', border=2)
            arrow(p, 'less', at, (row - 14) / 2, 14, LEFT)
            arrow(p, 'more', at + value - 14, (row - 14) / 2, 14, RIGHT)


# ---- the contacts

def contacts(p):
    left, top, w, h = page(p)
    columns, lines = (4 if p.wide else 3), 5
    y = LINE + BAR + 3
    high = (h - y - 3) / lines
    p.leaf('main_wnd', left, top, w, h)
    p.leaf('frame1', 0, 0, w, LINE, shape='net')
    with p.node('frame2', 0, LINE, w, h - LINE):
        p.bar(0, 0, w)
    flag(p, 'show_all', 24, 0, 340, LINE, 'pda_show_known_contacts')
    flag(p, 'auto_check', w - 230, 0, 210, LINE, 'pda_companions_auto')
    wide = rows(p, 'listbox', 4, y, w - 8, lines * high, high, columns)
    with p.node('contact_item', 0, 0, wide, high, shape='list_row_marks'):
        fh, sign = high - 24, 58
        fw = face(fh)
        at, low = fw + 28, high - 16 - sign
        photo(p, 'portrait', 12, 12, fw, fh)
        p.text('name', at, 8, wide - at - 8, 30, size=23, color=INK)
        p.text('rank', at, 38, wide - at - 8, 28, size=21, color=DIM)
        patch(p, at, low, sign)
        mark(p, 'trader', at + sign * .1, low + sign * .1, sign * .8, 'scales')
        mark(p, 'hand', at + sign + 18, low + sign / 2 - 17, 34, 'hand')
    hint(p)


# ---- the encyclopaedia

def encyclopedia(p):
    left, top, w, h = page(p)
    a, b, pw = (230, 300, 548) if p.wide else (200, 230, 330)
    margin = 30 if p.wide else 24
    x = a + b + 2 * BAR
    ph = pw * 200 / 393
    p.leaf('main_wnd', left, top, w, h)
    with p.node('frame1', 0, 0, a + BAR, h):
        upright(p, a, 0, h)
        p.leaf('caption', 0, 0, 4, 4)
    p.leaf('frame2', x, 0, w - x, h)
    with p.node('border', a + BAR, 0, b + BAR, h):
        upright(p, b, 0, h)

    wide = rows(p, 'category_list', 6, 6, a - 12, h - 12, 52, gap=2, margin=0)
    with p.node('category_item', 0, 0, wide, 52):
        chosen_row(p)
        p.head('name', 20, 0, wide - 50, 52, size=24, color=INK)
        mark(p, 'lock', 18, 16, 20, 'lock', 'text_muted')
        arrow(p, 'mark', wide - 32, 19, 14, RIGHT, INK)
    wide = rows(p, 'article_list', a + BAR + 6, 6, b - 10, h - 12, 48)
    with p.node('article_item', 0, 0, wide, 48):
        chosen_row(p)
        p.text('name', 14, 0, wide - 20, 48, size=23, color=INK)
        mark(p, 'lock', 14, 15, 18, 'lock', 'text_muted')

    line = 34
    words = w - x - pw - margin - 62
    with p.node('description'):
        # The bar stands apart from the words.
        rows(p, 'scrollbar', x + margin, 26, words + 28, (h - 52) // line * line, 2 * line)
        p.text('information', 0, 0, words, line, size=22, color=INK, valign='t', wrap=True, line=line)
    with p.node('pictures'):
        for i in range(3):
            photo(p, 'picture', w - pw - 12, 12 + i * (ph + 12), pw, ph)
    size = 240
    p.leaf('find', w - size - 12, 12, size, size, shape='inset')


# ---- the messages

def logs(p):
    left, top, w, h = page(p)
    y = LINE + BAR
    row = (h - y - 8) / 7
    p.leaf('main_wnd', left, top, w, h)
    p.leaf('background', 0, 0, w, LINE, shape='net')
    with p.node('center_background', 0, LINE, w, h - LINE):
        p.bar(0, 0, w)
    flag(p, 'filter_news', 24, 0, 290, LINE, 'pda_filter_news')
    flag(p, 'filter_talk', 330, 0, 290, LINE, 'pda_filter_talk')
    x, size = w - 270, 42
    for tag, at, turn in (('btn_prev_period', x, LEFT), ('btn_next_period', x + 210, RIGHT)):
        with p.node(tag, at, 5, size, size):
            p.leaf('shape', style='tool_button')
            with p.node('auto_static', 13, 13, 16, 16):
                p.leaf('shape', kind='chevron', fill='$text', border=2.6, turn=turn)
    p.head('period', x + 46, 0, 160, LINE, size=26, align='c', color=INK)

    wide = rows(p, 'logs_list', 6, y + 4, w - 10, h - y - 8, row)
    with p.node('logs_item', 0, 0, wide, row, shape='list_row_marks'):
        high = row - 16
        pw = round(high * 83 / 47)
        at = pw + 36
        photo(p, 'image', 12, 8, pw, high)
        p.text('caption_static', at, row / 2 - 38, wide - at - 200, 32, size=22, color=INK)
        picture(p, 'faction', 0, row / 2 - 38, 32, 32)
        p.text('date_static', wide - 128, row / 2 - 36, 100, 28, size=22, align='r', color=DIM)
        p.text('text_static', at, row / 2 + 2, wide - at - 60, 28, size=21, color=DIM, wrap=True)
        p.leaf('rule', 12, row - 2, wide - 36, 1.5, shape='rule')


if __name__ == '__main__':
    stats = ['stat_info:' + n for n in ('value', 'stat', 'stat_value')]
    feat = ['achievements_itm:' + n for n in ('name', 'icon', 'gives', 'hint_wnd:background', 'hint_wnd:text')]
    layout.write('pda_ranking.xml', ranking, keeps=[
        'main_wnd', *stats, *feat, 'player:portrait', 'player:name', 'achievements_background', 'achievements_wnd',
        'coc_ranking_background', 'coc_ranking_wnd', 'coc_ranking_itm:name', 'coc_ranking_wnd_actor',
        'coc_ranking_itm_actor:name'])
    layout.write('pda_relations.xml', relations, script='ui_pda_relations_tab', keeps=[
        'main_wnd', 'frame', 'center_background', 'btn_to_text', 'tab:caption', 'tab:faction', 'tab:cell', 'btn_all',
        'auto_check', 'companion_frame', 'companion_background', 'companion_wnd', 'hint_wnd:background',
        'hint_wnd:text'])
    layout.write('pda_contacts.xml', contacts, script='ui_pda_contacts_tab', keeps=[
        'main_wnd', 'frame1', 'frame2', 'listbox', 'auto_check', 'show_all', 'hint_wnd:background', 'hint_wnd:text'])
    layout.write('pda_encyclopedia.xml', encyclopedia, script='ui_pda_encyclopedia_tab', keeps=[
        'frame1:caption', 'frame2', 'border', 'article_list', 'category_list', 'description:scrollbar',
        'description:information'])
    layout.write('pda_logs.xml', logs, keeps=[
        'main_wnd', 'background', 'center_background', 'logs_list', 'logs_item:date_static', 'logs_item:caption_static',
        'logs_item:text_static', 'logs_item:image', 'filter_news', 'filter_talk', 'period', 'btn_prev_period',
        'btn_next_period'])
