# Writes ui_interface_colors.xml and ui_interface_colors_16.xml: the colours of the interface
# (src\xrInterface\Views\Menu\UIInterfaceColorsWnd.cpp) and the samples they are seen on.
#
#   python tools\ui\interface_colors_layout.py
#
# A sample is a node <template> of <templates>, its name a string in caption; another one is added there. It is drawn
# with the looks of the windows. <item section="..."> is the picture of that item: cell is the side of a cell, plate the
# look under it, count the number on it, fit_w and fit_h a place to shrink into, turn an item that stands upright. What
# lies over the items goes into <over>.
import layout
from layout import BAR, CELL, POST, STRIP, U, num

FACE = 150
HEAD = 150


class Sample:
    def __init__(self, p, w, h):
        self.p, self.w, self.h = p, w, h

    def item(self, section, x, y, cell=CELL, fit=None, **attrs):
        p = self.p
        if fit:
            attrs.update(fit_w=num(fit[0] * U * p.kx), fit_h=num(fit[1] * U))
        p.leaf('item', section=section, x_=num(x * U * p.kx), y_=num(y * U), cell=num(cell * U), **attrs)

    def look(self, x, y, w, h, style, **attrs):
        with self.p.node('auto_static', x, y, w, h):
            self.p.leaf('shape', style=style, **attrs)

    def say(self, x, y, w, h, words, size=20, color='text', align='l', stencil=False, **attrs):
        self.p.text('auto_static', x, y, w, h, words, size, color, align, stencil=stencil, **attrs)

    def sign(self, x, y, size, kind, color='text'):
        self.p.sign('auto_static', x, y, size, kind, color)

    def case(self, x, y, w, h):
        p = self.p
        p.plain(x, y, w, h, 'case')
        p.plain(x, y, w, POST, 'post')
        p.plain(x, y + h - POST, w, POST, 'post')
        p.post(x, y, h)
        p.post(x + w - POST, y, h)

    def person(self, x, y, w, name, size, friend=False, face_first=False):
        """The head of a side: a name or a sum on the punched sheet and the face."""
        p = self.p
        face = x if face_first else x + w - FACE
        sheet = x + FACE + BAR if face_first else x
        p.plain(sheet, y, w - FACE - BAR, HEAD, 'net')
        self.look(face, y, FACE, HEAD, 'inset')
        self.sign(face + 35, y + 35, 80, 'gasmask', 'text_muted')
        p.plain(face, y, FACE, HEAD, 'portrait_frame')
        p.plain(sheet + (-BAR if face_first else w - FACE - BAR), y, BAR, HEAD, 'post')
        self.say(sheet + 26, y, w - FACE - BAR - 36, HEAD, name, size, stencil=True)
        if friend:
            p.plain(sheet + w - FACE - BAR - 60, y + HEAD / 2 - 8, 16, 16, 'attitude_friend')
        p.rail(x, y + HEAD, w)

    def scale(self, x, y, w, h, share, color, **attrs):
        self.look(x, y, w, h, 'bar_fill', fill='$' + color, fraction=share, every=5, **attrs)

    def bag(self, x, y, w, rows, items):
        """The cells in the middle of a side: each thing by its column, its row and what else it has."""
        cols = int(w // CELL)
        left = x + (w - cols * CELL) / 2
        self.look(left, y, cols * CELL, rows * CELL, 'cell_grid', fraction=cols, every=rows)
        for section, col, row, given in items:
            if col < cols and row < rows:
                self.item(section, left + col * CELL, y + row * CELL, **given)
        return left

    # ---- the samples
    def inventory(self):
        p, h = self.p, self.h
        bag = min(self.w, 718)
        x = 0 if p.wide else (self.w - bag) / 2
        self.case(x, 0, self.w if p.wide else bag, h)
        inside, w = x + POST, bag - 2 * POST
        self.person(inside, POST, w, 'st_da_colors_tpl_money', 40)
        y = POST + HEAD + POST + 14
        p.tool('auto_static', inside + 14, y, 'sort')
        kinds = ('grid', 'pistol', 'helmet', 'cutlery', 'medkit', 'gem', 'gear')
        for i, kind in enumerate(kinds):
            at = inside + (w - 44 * len(kinds)) / 2 + 44 * i
            if i:
                p.tool('auto_static', at, y, kind)
                continue
            with p.node('auto_static', at, y, 42, 42):
                p.leaf('shape', style='tool_button', fill='$button_fill', mark='low', mark_size=2.8, mark_color='$accent')
                p.sign('auto_static', 9, 9, 24, kind, 'button_text')
        p.tool('auto_static', inside + w - 56, y, 'keyboard')
        self.bag(inside, y + 58, w, 9, [
            ('wpn_ak74', 0, 0, dict(plate='cell_selected')),
            ('ammo_5.45x39_fmj', 5, 0, dict(count=60)),
            ('ammo_9x18_fmj', 7, 0, dict(count=50)),
            ('wpn_toz34', 0, 2, {}),
            ('grenade_f1', 6, 2, dict(count=2)),
            ('medkit', 7, 2, {}),
            ('bandage', 8, 2, dict(count=3)),
            ('novice_outfit', 0, 4, {}),
            ('helm_respirator', 2, 4, {}),
            ('bread', 4, 4, {}),
            ('conserva', 5, 4, dict(count=2)),
            ('kolbasa', 6, 4, {}),
            ('vodka', 7, 4, dict(plate='cell_marked')),
            ('antirad', 8, 4, {}),
            ('detector_simple', 4, 5, {}),
            ('energy_drink', 5, 5, dict(count=4)),
        ])
        y = h - POST - 50
        self.sign(inside + 14, y, 26, 'weight')
        self.say(inside + 50, y - 2, 130, 30, 'st_da_colors_tpl_weight', 26, stencil=True)
        self.look(inside + 184, y + 5, w - 200, 16, 'load_fill', fill='$tip_bar', fraction=.64)
        p.plain(inside + 184 + (w - 200) * .67, y - 1, 2, 28, 'load_mark')
        if p.wide:
            self.worn(x + bag, self.w - bag - POST)

    def worn(self, x, w):
        p, h = self.p, self.h
        p.post(x - POST, 0, h)
        top = POST + 34
        p.plain(x + 14, top, w - 28, 300, 'tooltip')
        self.say(x + 36, top + 14, 200, 40, 'st_da_colors_tpl_ak', 28, stencil=True)
        self.sign(x + w - 150, top + 22, 24, 'weight', 'text_dim')
        self.say(x + w - 146, top + 14, 110, 40, 'st_da_colors_tpl_ak_weight', 22, align='r', stencil=True)
        p.rule(x + 36, top + 66, w - 72)
        half = (w - 72 - 24) / 2
        for i, (kind, share, color) in enumerate((('wrench', .7, 'warn'), ('gear', .6, 'tip_bar'), ('crosshair', .74, 'tip_bar'),
                                                  ('hand', .68, 'tip_bar'), ('burst', .5, 'tip_bar'), ('gauge', .62, 'tip_bar'))):
            at, y = x + 36 + i % 2 * (half + 24), top + 86 + i // 2 * 42
            self.sign(at, y, 24, kind, 'text_dim')
            self.scale(at + 36, y + 3, half - 36, 18, share, color)
        self.say(x + 36, top + 216, w - 72, 60, 'st_da_colors_tpl_ak_text', 20, 'text_dim', wrap=True)

        top = POST + 370
        p.bar(x, top, w)
        step = (w + BAR) / 4
        for i, section in enumerate(('bandage', 'medkit', 'conserva', None)):
            if i:
                p.plain(x + i * step - BAR, top + BAR, BAR, 84, 'post')
            if section:
                self.item(section, x + i * step + 6, top + BAR + 6, fit=(step - BAR - 12, 72))
            self.say(x + i * step + 8, top + BAR + 58, 40, 22, 'st_da_colors_tpl_f%d' % (i + 1), 18, 'text_muted')
        p.bar(x, top + BAR + 84, w)
        y = top + 130
        for kind, share, color, tall in (('heart', .78, 'health', 28), ('cutlery', .62, 'satiety', 18)):
            self.sign(x + 16, y, 28, kind, color)
            self.scale(x + 58, y + (28 - tall) / 2, w - 74, tall, share, color)
            y += 44
        half = (w - 56) / 2
        for i, (kind, share) in enumerate((('trefoil', .2), ('psi', .05), ('biohazard', .27), ('claw', .34), ('bolt', .3), ('shield', .48),
                                           ('flame', .27), ('impact', .54))):
            at = x + 16 + i % 2 * (half + 24)
            self.sign(at, y + 12 + i // 2 * 38, 24, kind, 'text_dim')
            self.scale(at + 34, y + 15 + i // 2 * 38, half - 34, 18, share, 'protection')

    def trade(self):
        p, w, h = self.p, self.w, self.h
        self.case(0, 0, w, h)
        half = (w - 3 * POST) / 2
        p.post(POST + half, 0, h)
        sides = (('st_da_colors_tpl_money', 40, False, 'st_da_colors_tpl_sell', 'st_da_colors_tpl_sum0', [('ammo_9x18_fmj', 0, 0, dict(count=50))], [
                    ('wpn_ak74', 0, 0, {}), ('medkit', 5, 0, dict(plate='cell_selected')), ('bandage', 6, 0, dict(count=5)),
                    ('wpn_toz34', 0, 2, {}), ('kolbasa', 5, 2, {}), ('conserva', 6, 2, dict(count=2)), ('grenade_f1', 5, 3, dict(count=2)),
                    ('energy_drink', 6, 3, {})]),
                 ('st_da_colors_tpl_trader', 30, True, 'st_da_colors_tpl_buy', 'st_da_colors_tpl_sum1', [('wpn_pm', 0, 0, {})], [
                    ('wpn_mosin', 0, 0, {}), ('ammo_12x70_buck', 5, 1, dict(count=20)), ('stalker_outfit', 0, 2, {}),
                    ('helm_respirator', 3, 2, {}), ('vodka', 5, 2, {}), ('antirad', 6, 2, {}), ('bread', 5, 3, {})]))
        for i, (name, size, friend, act, total, table, rest) in enumerate(sides):
            x = POST + i * (half + POST)
            self.person(x, POST, half, name, size, friend)
            y = POST + HEAD + POST
            self.p.well(x + 6, y + 6, half - 12, 2 * CELL + 12)
            self.bag(x, y + 12, half - 12, 2, table)
            y += 2 * CELL + 24
            p.rail(x, y, half)
            with p.node('auto_static', x + 6, y + 20, half - 12, 54):
                p.leaf('shape', style='button_primary')
                p.leaf('text', text=act, font=p.font(24, True), align='c', vert_align='c')
            self.say(x + half / 2, y + 20, half / 2 - 24, 54, total, 24, 'button_text', 'r', True)
            p.rail(x, y + 80, half)
            y += 80 + POST + 12
            self.bag(x, y, half, int((h - POST - y - 6) // CELL), rest)

    def dialog(self):
        p = self.p
        w, h = min(self.w, 858), 792
        x, y = (self.w - w) / 2, (self.h - h) / 2
        self.case(x, y, w, h)
        inside, iw = x + POST, w - 2 * POST
        self.person(inside, y + POST, iw, 'st_da_colors_tpl_trader', 40, True, True)
        log = y + POST + HEAD + POST
        for i, (words, answer) in enumerate((('st_da_colors_tpl_line1', False), ('st_da_colors_tpl_line2', True), ('st_da_colors_tpl_line3', False))):
            self.say(inside + (160 if answer else 28), log + 24 + i * 54, iw - 190, 34, words, 21, 'text_dim' if answer else 'text')
        rows = y + h - POST - 314
        p.rail(inside, rows, iw)
        for i in range(4):
            self.say(inside + 36, rows + 34 + i * 54, iw - 72, 34, 'st_da_colors_tpl_ask%d' % (i + 1), 21, 'text_dim')
        with p.node('auto_static', inside + 8, y + h - POST - 60, iw - 16, 52):
            p.leaf('shape', style='button_primary')
            p.leaf('text', text='st_da_colors_tpl_trade', font=p.font(24, True), align='c', vert_align='c')


SAMPLES = (('inventory', Sample.inventory), ('trade', Sample.trade), ('dialog', Sample.dialog))
ROWS = (('h', 518), ('s', 570), ('v', 622), ('r', 690), ('g', 742), ('b', 794))


def field(p, x, y, w, h):
    with p.node('field', x, y, w, h, max_symb_count=10):
        p.leaf('shape', style='field')
        p.leaf('text', font=p.font(20, False), align='c', vert_align='c', color='$text')


def window(p):
    left = 562 if p.wide else 480     # the pane of the choice
    foot = p.H - POST - STRIP - BAR
    edge = left - 16                  # where its rows end
    with p.node('main', 0, 0, p.W, p.H):
        p.plain(0, 0, p.W, p.H, 'case')
        p.plain(POST, p.H - POST - STRIP, p.W - 2 * POST, STRIP, 'strip')
        p.bar(0, foot, p.W)
        p.post(POST + left, POST, foot - POST)
        p.rail(POST, 315, left)
        p.plain(0, 0, p.W, POST, 'post')
        p.plain(0, p.H - POST, p.W, POST, 'post')
        p.post(0, 0, p.H)
        p.post(p.W - POST, 0, p.H)
    p.leaf('hint_strip', POST, p.H - POST - STRIP, p.W - 2 * POST, STRIP)

    p.comment('The palettes of ui_themes.xml: a row each, the two colours it grows from and its name.')
    p.leaf('palettes', 28, 34, left - 30, 272, always_show_scroll=0, vert_interval=num(6 * U), scroll_profile='thin')
    with p.node('palette', 0, 0, left - 30, 62):
        p.leaf('shape', style='list_row_chosen', mark='left', mark_size=num(4 * U), mark_color='$accent')
        p.leaf('text', x_=num(194 * U * p.kx), font=p.font(21, False), align='l', vert_align='c')
        p.leaf('main', 14, 10, 78, 42, line='$panel_edge', border=.7)
        p.leaf('accent', 92, 10, 78, 42, line='$panel_edge', border=.7)

    each = (edge - 40 - 84) / 2
    for i, name in enumerate(('main', 'accent')):
        x = 84 + i * each
        with p.node('target_' + name, x, 350, each, 46):
            p.leaf('shape', style='tab')
            p.leaf('text', text='st_da_colors_' + name, x_=num(16 * U * p.kx), font=p.font(24, True), align='c', vert_align='c')
        p.leaf('target_%s_swatch' % name, x + 12, 363, 20, 20, line='$panel_edge', border=.7)

    p.comment('The scales, the numbers and the two hexes set the same colour; the left half of the plate is the colour it was.')
    with p.node('picker', 0, 0, 14 + left, foot):
        half = (edge - 42) / 2
        p.leaf('old', 42, 414, half, 60, line='$panel_edge', border=.7)
        p.leaf('new', 42 + half, 414, half, 60, line='$panel_edge', border=.7)
        for name, middle in ROWS:
            with p.node('row_' + name):
                p.text('caption', 42, middle - 17, 146, 34, 'st_da_colors_' + name, 21)
                p.leaf('track', 190, middle - 14, edge - 84 - 16 - 190, 28)
                field(p, edge - 84, middle - 17, 84, 34)
        wide = 142 if p.wide else 106
        second = edge - wide
        for name, x, at in (('hex_srgb', 42, 42 + (94 if p.wide else 88)), ('hex_linear', second - (100 if p.wide else 96), second)):
            with p.node(name):
                p.text('caption', x, 844, at - x - 6, 36, 'st_da_colors_' + name, 18, 'text_muted')
                field(p, at, 844, wide, 36)

    x = POST + left + POST + (43 if p.wide else 22)
    w = p.W - x - (60 if p.wide else 36)
    with p.node('template', x, 38, 300, 42, list_length=8, always_show_scroll=0):
        p.leaf('list_font', font=p.font(20, False), color='$text')
    p.leaf('preview', x, 110, w, 880)
    with p.node('templates'):
        for name, draw in SAMPLES:
            with p.node('template', 0, 0, w, 880, id=name, caption='st_da_colors_tpl_' + name):
                draw(Sample(p, w, 880))


if __name__ == '__main__':
    layout.write('ui_interface_colors.xml', window, keeps=['main', 'hint_strip', 'preview', 'template', 'templates:template', 'palettes', 'palette:main',
        'palette:accent', 'target_main', 'target_main_swatch', 'target_accent', 'target_accent_swatch', 'picker:old', 'picker:new',
        'picker:hex_srgb:caption', 'picker:hex_srgb:field', 'picker:hex_linear:caption', 'picker:hex_linear:field'] +
        ['picker:row_%s:%s' % (name, part) for name, _ in ROWS for part in ('caption', 'track', 'field')])
