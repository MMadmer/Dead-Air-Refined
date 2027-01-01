# Writes configs\ui\actor_menu.xml (4:3) and actor_menu_16.xml (16:9): the window of things (CUIActorMenu) - the bag and what
# is worn, the search of a body or a box, the trade, the things before a technician. The row of tools over a grid is
# actor_menu_tools.xml, the panel of hotkeys actor_menu_hotkeys.xml, the bench inventory_bench.xml.
#
#   python tools\ui\actor_menu_layout.py
import layout
from effect_rows import EFFECT
from layout import BAR, CELL, POST, SCROLL, STRIP, U

IH = 924                        # the height of the pane, over the hints
HEAD, BEAM = 150, 158           # the head of a pane: who it is about; where what is under it begins
ORDER, GRID = 172, 226          # the row of tools, the grid under it
TABLE, SLAB, REST = 168, 442, 570   # of a trade: the table, the sum with its button, the rest of the things
SLAB_H = 54
SIDE, SLOTS = 146, 514          # the outer columns of what is worn, their height
LONG = 418                      # where the long arms end
HEAD_END, SUIT_END = 138, 360   # the same of the helmet and the suit
QUICK, BELT, STATE = 522, 614, 698
RACK = 584                      # before a technician: where the places of what he works on begin
WORKING = {name for name, *_ in EFFECT if name not in ('boost_satiety', 'boost_bleeding', 'boost_radiation', 'boost_anabiotic', 'boost_time')}
COMB, COMB_H = 76, 7            # the scale of the wear between its brackets
LEFT = 52                       # the same in a number, beside it

# The place, its node, the scale of its wear, the light over it, its cover, the sign while it is empty.
PLACES = {
    'grenade': ('dragdrop_binocular', None, 'binocular_slot_highlight', None, 'grenade'),   # grenades and binoculars lie in one place
    'first': ('dragdrop_pistol', 'progess_bar_weapon1', 'inv_slot2_highlight', None, 'rifle'),
    'second': ('dragdrop_automatic', 'progess_bar_weapon2', 'inv_slot3_highlight', None, 'rifle'),
    'sidearm': ('dragdrop_sidearm', 'progess_bar_sidearm', 'sidearm_highlight', None, 'pistol'),
    'knife': ('dragdrop_knife', 'progess_bar_knife', 'knife_highlight', None, 'knife'),
    'helmet': ('dragdrop_helmet', 'progess_bar_helmet', 'helmet_slot_highlight', 'helmet_over', 'helmet'),
    'outfit': ('dragdrop_outfit', 'progess_bar_outfit', 'outfit_slot_highlight', None, 'shield'),
    'backpack': ('dragdrop_backpack', 'progess_bar_backpack', 'backpack_slot_highlight', 'backpack_over', 'pack'),
    'detector': ('dragdrop_detector', None, 'detector_slot_highlight', None, 'gauge'),
}
CELLS = {'first': (2, 6), 'second': (2, 6), 'helmet': (2, 2), 'outfit': (2, 3), 'backpack': (2, 2)}   # the others: two in a row
UPRIGHT = ('first', 'second')
GUARDS = (('radia_sensor', 'trefoil', 'st_da_state_radiation'), ('acid_sensor', 'biohazard', 'st_da_state_chemical'),
          ('shock_sensor', 'bolt', 'st_da_state_shock'), ('fire_sensor', 'flame', 'st_da_state_burn'),
          ('psi_sensor', 'psi', 'st_da_state_psi'), ('wound_sensor', 'claw', 'st_da_state_wound'),
          ('fire_wound_sensor', 'shield', 'st_da_state_fire_wound'), ('power_sensor', 'runner', 'st_da_state_power'))
SOUNDS = (('snd_open', 'inv_open'), ('snd_close', 'inv_close'), ('snd_item_to_slot', 'inv_slot'), ('snd_item_to_belt', 'inv_belt'),
          ('snd_item_to_ruck', 'inv_ruck'), ('snd_properties', 'inv_properties'), ('snd_drop_item', 'inv_drop'),
          ('snd_attach_addon', 'inv_attach_addon'), ('snd_detach_addon', 'inv_detach_addon'), ('snd_item_use', 'inv_slot'))


class Window:
    def __init__(self, p):
        self.p = p
        self.own = 650 if p.wide else 420       # the widths of the panes: the bag, what is worn, the other side
        self.worn = 494 if p.wide else 462
        self.x1, self.x2 = POST, 2 * POST + self.own
        self.x3 = self.x2 + self.worn + POST
        self.other = p.W - POST - self.x3
        self.shelf = 650 if p.wide else 212     # the bag before a technician
        self.face = round(HEAD * 1.16)

    # ---- pieces
    def cell(self, px):
        """The engine counts the sides of a cell in whole units."""
        return round(px * U * self.p.kx), round(px * U)

    def back(self, units, across):
        """Units of the layout as pixels of the design."""
        return units / U / (self.p.kx if across else 1)

    def case(self, w):
        """The body of the window."""
        self.p.pane(POST, POST, w - 2 * POST, IH)

    def head(self, x, w):
        """What the money or the name lies on, and the frame of the face."""
        p, name = self.p, w - self.face - BAR
        p.plain(x, POST, name, HEAD, 'net')
        p.plain(x + name + BAR, POST, self.face, HEAD, 'inset')
        p.plain(x + name, POST, BAR, HEAD, 'post')
        p.bar(x, POST + HEAD, w)

    def person(self, node, x, w, stranger):
        p, name = self.p, w - self.face - BAR
        with p.node(node, x, POST, w, HEAD):
            with p.node('icon', name + BAR, 0, self.face, HEAD, stretch=1):
                p.leaf('deadbody', color='$text_muted')
            p.leaf('icon_over', name + BAR, 0, self.face, HEAD, shape='portrait_frame')
            if stranger:
                p.comment('alone_y: with neither a patch nor money under it')
                with p.node('name_static', 18, 8, name - 72, 46, alone_y=layout.num((HEAD - 46) / 2 * U)):
                    p.words('', 30, 'text', stencil=True)
                p.comment('x: how far behind the name; which look it has is said by the attitude')
                p.leaf('attitude_sign', 22, 0, 16, 16, shape='attitude_neutral')
                p.leaf('commumity_icon', 14, HEAD - 86, 76, 76, stretch=1)

    def looks(self, sign=None, style=None, turn=None):
        p = self.p
        with p.node('cells', style=style):
            if sign:
                p.leaf('empty', kind=sign, fill='$text_muted#59', turn=turn)
            for look in ('item', 'selected', 'marked', 'related', 'blocked', 'drop', 'picked', 'dim'):
                p.leaf(look, style='cell_' + look)

    def grid(self, node, x, y, w, rows, cell=CELL, cols=None, margin=0):
        """A grid in the middle of a pane, its thin scroll bar behind the last column."""
        p = self.p
        cw, ch = self.cell(cell)
        cols = cols or int((w - 2 * margin - SCROLL) // self.back(cw, True))
        across = self.back(cw * cols, True)
        with p.node(node, x + (w - across) / 2, POST + y, across + BAR + SCROLL, self.back(ch * rows, False), cell_width=cw,
                    cell_height=ch, rows_num=rows, cols_num=cols, a=255, unlimited=1, group_similar=1, always_show_scroll=0,
                    condition_progress_bar=1, scroll_profile='thin'):
            self.looks(style='cell_grid')

    def place(self, name, x, y, w, h, cell=CELL, upright=None, bench=False):
        """A place on the player: bare glass between bars, the thing hangs in the middle of it."""
        p = self.p
        node, wear, light, cover, sign = PLACES[name]
        cols, rows = CELLS.get(name, (2, 1))
        upright = name in UPRIGHT if upright is None else upright
        if name in UPRIGHT and not upright:
            cols, rows = rows, cols
        cw, ch = self.cell(cell)
        given = dict(cell_width=cw, cell_height=ch, rows_num=rows, cols_num=cols)
        if upright:
            given['vertical_placement'] = 1
        x, y = x + 4, POST + y + 4
        if bench:
            p.leaf(node, x, y, w - 8, h - 8, **given)
            return
        with p.node(node, x, y, w - 8, h - 8, custom_placement=0, a=0, virtual_cells=1, vc_vert_align='c', vc_horiz_align='c', **given):
            self.looks(sign, turn=1 if upright else None)
        if wear:
            self.comb(wear, x + (w - 8 - COMB - LEFT) / 2, y + h - 8 - 14)
        p.leaf(light, x - 4, y - 4, w, h, shape='slot_related')
        if cover:
            with p.node(cover, x - 4, y - 4, w, h, shape='blocker'):
                p.sign('auto_static', w / 2 - 14, h / 2 - 14, 28, 'cross', 'text_muted')

    def comb(self, node, x, y):
        """How worn a thing is, by the colours of the theme."""
        p, foot = self.p, 6
        inner = COMB - 2 * foot
        with p.node(node, x + foot, y, inner, COMB_H - 3, horz=1, min=0, max=1, pos=0):
            with p.node('background', 0, 0, inner, COMB_H - 3):
                for bx, by, w, h in ((-foot, -1, 2, COMB_H), (-foot, COMB_H - 2, foot, 1), (inner + foot - 2, -1, 2, COMB_H),
                                     (inner, COMB_H - 2, foot, 1)):
                    with p.node('auto_static', bx, by, w, h, stretch=1):
                        p.leaf('shape', fill='$text_muted#CC')
            with p.node('progress'):
                p.leaf('shape', style='wear')
            p.text('percent', inner + foot, (COMB_H - 3 - 22) / 2, LEFT, 22, size=18, align='c')

    def load(self, who, x, y, w):
        """One number and one scale, notched where the overload begins; both limits are in its hint. A narrow place has no scale."""
        p = self.p
        p.text(who + '_weight', x + 34, y, 110, 30, size=26, stencil=True)
        if w > 300:
            with p.node(who + '_weight_bar', x + 146, y + 7, w - 146, 16, hint_delay=500):
                for part in ('track', 'fill', 'mark'):
                    p.leaf(part, shape='load_' + part)
                p.leaf('normal', color='$tip_bar')
                p.leaf('overload', color='$warn')
                p.leaf('slow', color='$bad')

    def slab(self, node, x, w, words, hint):
        with self.p.node(node, x + 8, POST + SLAB, w - 16, SLAB_H, hint=hint):
            self.p.leaf('window_name', text=node)
            self.p.leaf('shape', style='button_primary')
            self.p.leaf('text', text=words, **self.p.font(24, True), align='c', vert_align='c')

    def deal(self, node, x, w):
        """What a side of a trade has besides its grids: the table, the bars, on the button the weight and the sum."""
        p = self.p
        with p.node(node, x, POST, w, REST + 40):
            p.well(8, TABLE, w - 16, 4 * CELL + 12)
            p.bar(0, 422, w)
            p.bar(0, 502, w)
            p.sign('trade_caption', 28, SLAB + 15, 24, 'weight', 'button_text')
            p.text('trade_weight_max', 60, SLAB, 130, SLAB_H, size=22, color='button_text', stencil=True)
            p.text('trade_price', w / 2, SLAB, w / 2 - 28, SLAB_H, size=26, color='button_text', align='r', stencil=True)

    def hint(self):
        p = self.p
        with p.node('hint_wnd', 0, 0, 450, 169):
            p.leaf('background', 0, 0, 450, 169, border=10, shape='tooltip')
            with p.node('text', 17, 14, 416, 141, always_show_scroll=0, fit_to_height=1, complex_mode=1):
                p.leaf('font', **p.font(20, False), color='$text_dim', align='l', vert_align='t')

    def info_places(self):
        p = self.p
        p.comment('With a gamepad: where the card of the chosen thing stands, so that it does not cover those beside it. Of the tops it takes '
                  'the lowest one it fits under; info_back lies under it down to the bottom of the room.')
        with p.node('info_places'):
            p.leaf('inventory', self.x3 + 12, POST, 432, IH)
            p.leaf('upgrade', 2 * POST + self.shelf + 12, POST + 8, 432, IH - 8)
            for mode in ('search', 'trade'):
                with p.node(mode, self.x2, POST, self.worn, IH):
                    for top in (SUIT_END + BAR, QUICK, BELT, STATE):
                        p.raw('<top y="%s"/>' % layout.num((p.off[1] + POST + top) * U))
        with p.node('info_back', self.x2, POST, self.worn, IH):
            p.leaf('shape', kind='glass', fill='$panel')

    # ---- the steel of the panes
    def frame(self):
        p, x, w = self.p, self.x2, self.worn
        self.head(self.x1, self.own)
        p.sign('auto_static', self.x1 + 16, POST + IH - 47, 24, 'weight', 'text_dim')
        p.post(x - POST, POST, IH)
        right = x + w - SIDE
        for at in (x + SIDE, right - BAR):
            p.plain(at, POST, BAR, SLOTS, 'post')
        for at in (x, right):
            p.bar(at, POST + 88, SIDE)
            p.bar(at, POST + LONG, SIDE)
        middle = x + SIDE + BAR
        for y in (HEAD_END, SUIT_END):
            p.bar(middle, POST + y, w - 2 * (SIDE + BAR))
        for y in (SLOTS, BELT - BAR, STATE - BAR):
            p.bar(x, POST + y, w)
        step = self.quick_step()
        for i in range(1, 4):
            p.plain(x + i * step - BAR, POST + QUICK, BAR, 84, 'post')

    def bench_frame(self):
        p, x, w = self.p, self.x1, self.shelf
        if p.wide:
            self.head(x, w)
            p.sign('auto_static', x + 16, POST + RACK - 49, 24, 'weight', 'text_dim')
        else:
            p.plain(x, POST, w, 118, 'net')
            p.bar(x, POST + 118, w)
            p.sign('auto_static', x + 12, POST + IH - 47, 24, 'weight', 'text_dim')
        p.post(x + w, POST, IH)
        for bx, by, bw, bh in self.rack()[1]:
            p.plain(x + bx, POST + by, bw, bh, 'post' if bh > bw else 'bar')

    # ---- what is worn
    def worn_places(self):
        p, x, w = self.p, self.x2, self.worn
        middle, inner, right = x + SIDE + BAR, w - 2 * (SIDE + BAR), x + w - SIDE
        self.place('grenade', x, 0, SIDE, 88)
        low = LONG + BAR
        self.place('first', x, 96, SIDE, LONG - 96, 50)
        self.place('sidearm', x, low, SIDE, SLOTS - low)
        self.place('helmet', middle, 0, inner, HEAD_END)
        self.place('outfit', middle, HEAD_END + BAR, inner, SUIT_END - HEAD_END - BAR)
        self.place('backpack', middle, SUIT_END + BAR, inner, SLOTS - SUIT_END - BAR)
        self.place('detector', right, 0, SIDE, 88)
        self.place('second', right, 96, SIDE, LONG - 96, 50)
        self.place('knife', right, low, SIDE, SLOTS - low)

    def rack(self):
        """Before a technician: the places of what he can work on and the bars between them."""
        top, bars = (RACK if self.p.wide else 484), []
        bars.append((0, top - BAR, self.shelf, BAR))
        if self.p.wide:
            h, x, places = IH - top, 0, []
            half = (h - BAR) / 2
            for w, column in ((120, (('first', 48),)), (120, (('second', 48),)), (112, (('sidearm', 46), ('knife', 46))),
                              (126, (('helmet', 52), ('backpack', 52))), (140, (('outfit', 60),))):
                each = half if len(column) == 2 else h
                for i, (name, cell) in enumerate(column):
                    places.append((name, x, top + i * (each + BAR), w, each, cell))
                if len(column) == 2:
                    bars.append((x, top + half, w, BAR))
                x += w + BAR
                if x < self.shelf:
                    bars.append((x - BAR, top, BAR, h))
            return places, bars
        w = (self.shelf - BAR) / 2
        places = [('first', 0, top, self.shelf, 72, 32), ('second', 0, top + 80, self.shelf, 72, 32),
                  ('sidearm', 0, top + 160, w, 62, 38), ('knife', 0, top + 230, w, 62, 38),
                  ('outfit', w + BAR, top + 160, w, 132, 38), ('helmet', 0, top + 300, w, 76, 31),
                  ('backpack', w + BAR, top + 300, w, 76, 31)]
        bars += [(0, top + 72, self.shelf, BAR), (0, top + 152, self.shelf, BAR), (0, top + 222, w, BAR),
                 (0, top + 292, self.shelf, BAR), (w, top + 160, BAR, 132), (w, top + 300, BAR, 76), (0, top + 376, self.shelf, BAR)]
        return places, bars

    def quick_step(self):
        return (self.worn + BAR) / 4

    def quick(self):
        p, step = self.p, self.quick_step()
        cw, ch = self.cell(CELL)
        gap = round(step * U * p.kx) - cw
        step = self.back(cw + gap, True)
        x, y = self.x2 + (step - BAR - self.back(cw, True)) / 2, POST + QUICK + 5
        with p.node('dragdrop_quick_slots', x, y, 3 * step + self.back(cw, True), self.back(ch, False), cell_width=cw, cell_height=ch,
                    a=0, rows_num=1, cols_num=4, cell_sp_x=gap, cell_sp_y=0, custom_placement=1):
            self.looks()
        p.leaf('quick_slot_highlight', self.x2, POST + QUICK, step - BAR, 84, dx=cw + gap, shape='slot_related')
        for i in range(4):
            p.text('quick_slot%d_text' % (i + 1), self.x2 + i * step + 8, POST + QUICK + 58, 60, 22, 'quick_use_str_%d' % (i + 1),
                   size=18, color='text_muted')

    def belt(self):
        """The engine keeps the cells the outfit gives in the middle, and makes them narrower when there are more than fit."""
        p = self.p
        cols = 7
        cw, ch = round(66 * U * p.kx), round(66 * U)
        if self.back(cw * cols, True) > self.worn - 8:
            cw = int((self.worn - 8) * U * p.kx / cols)
        across = self.back(cw * cols, True)
        x, y = self.x2 + (self.worn - across) / 2, POST + BELT + 5
        with p.node('dragdrop_belt', x, y, across, self.back(ch, False), cell_width=cw, cell_height=ch, rows_num=1, cols_num=cols, a=0):
            self.looks('trefoil')
        p.leaf('artefact_slot_highlight', x, y, self.back(cw, True), self.back(ch, False), dx=cw, shape='slot_related')

    def state(self):
        p, w = self.p, self.worn
        with p.node('actor_state_info', self.x2, POST + STATE, w, IH - STATE):
            self.hint()
            p.sign('auto_static', 16, 14, 28, 'heart', 'text')
            self.scale('health_state', 58, 14, w - 116, 28, 'st_da_state_health', '$health')
            p.sign('auto_static', 16, 54, 28, 'cutlery', 'text')
            p.comment('satiety, whatever its name')
            self.scale('stamina_state', 58, 59, w - 116, 18, 'st_da_state_satiety', '$satiety', 0)
            self.degrees('bleeding_state', w - 44, 14, 'drop', 'st_da_state_bleeding', light_anim='ui_slow_blinking', la_cyclic=1,
                         la_texture=1, la_text=0, la_alpha=1)
            p.comment('the dose that was measured last, dim before the first measurement')
            p.sign('auto_static', w - 44, 54, 28, 'trefoil', 'text_muted')
            self.degrees('radiation_state', w - 44, 54, 'trefoil', 'st_da_measured_dose_hint')
            each = (w - 56) / 2
            for i, (node, kind, hint) in enumerate(GUARDS):
                with p.node(node, 16 + i // 4 * (each + 24), 100 + i % 4 * 31, each, 24):
                    p.leaf('hint_text', text=hint, delay=800)
                    p.sign('icon', 0, 0, 24, kind)
                    self.bar(34, 3, each - 34, 18, '$protection')
            self.effects(self.x3 - self.x2 + POST, IH - STATE - 60)

    def effects(self, x, y):
        p, w, h = self.p, 212, 68
        p.comment('the medicines that work now, beside the window while nothing else stands there: the sign in the ring '
                  'of the time that is left and how strongly each works; the name is in the hint. It is as wide and as high as '
                  'they are, its lower edge stays')
        with p.node('effects', x, y, w, 60, shape='case'):
            with p.node('rows', 16, 10, w - 32, h):
                for name, kind, magnitude, unit, more in EFFECT:
                    if name not in WORKING:
                        continue
                    with p.node(name, 0, 0, w - 32, h):
                        with p.node('caption', 19, (h - 60) / 2 + 10, 22, 22):
                            p.leaf('shape', kind=kind, fill='$text')
                        p.dial('time', 0, (h - 60) / 2, 60, low=13)
                        p.text('value', 74, 0, w - 106, h, size=20, valign='c', magnitude=magnitude, unit_str=unit, **more)

    def scale(self, node, x, y, w, h, hint, color, every=5):
        with self.p.node(node, x, y, w, h):
            self.p.leaf('hint_text', text=hint, delay=800)
            self.bar(0, 0, w, h, color, every)

    def bar(self, x, y, w, h, color, every=5):
        p = self.p
        with p.node('state_progress', x, y, w, h, horz=1, min=0, max=1, pos=0):
            with p.node('progress'):
                p.leaf('shape', style='bar_fill', fill=color, segment=layout.num(5 * U), gap=layout.num(2 * U), every=every)
            p.leaf('background', shape='bar_track')

    def degrees(self, node, x, y, kind, hint, **anim):
        with self.p.node(node, x, y, 28, 28):
            self.p.leaf('hint_text', text=hint, delay=800)
            for icon, color in (('icon', 'good'), ('icon2', 'warn'), ('icon3', 'bad')):
                with self.p.node(icon, 0, 0, 28, 28, **anim):
                    self.p.leaf('shape', kind=kind, fill='$' + color)

    # ---- the whole
    def write(self):
        p = self.p
        with p.node('properties_box'):
            with p.node('shape', style='menu', mark='left', mark_size=layout.num(4 * U), mark_color='$accent_dim'):
                pass
            with p.node('list', 0, 0, 10, 10, item_height=layout.num(42 * U), always_show_scroll=0, can_select=1,
                        top_indent=layout.num(8 * U), bottom_indent=layout.num(8 * U), right_ident=layout.num(24 * U * p.kx),
                        left_ident=layout.num(24 * U * p.kx), scroll_profile='thin'):
                p.leaf('font', **p.font(20, False), color='$text')
                p.leaf('item', shape='menu_row')

        p.comment('The case with one side in it; the frame of its panes lies over the wider one, too.')
        with p.whole('main'):
            self.case(self.x3)
        p.comment('The case with both sides, for a trade and a search, and before a technician.')
        with p.node('left_background', 0, 0, p.W, p.H):
            self.case(p.W)
        with p.node('frame', 0, 0, p.W, p.H):
            self.frame()
        p.comment('Beside the other side and over its head: the bench of a technician has its own.')
        with p.node('other_frame', 0, 0, p.W, p.H):
            self.head(self.x3, self.other)
            p.post(self.x3 - POST, POST, IH)

        self.person('actor_ch_info', self.x1, self.own, False)
        purse = self.own - self.face - BAR
        p.text('actor_money_static', self.x1 + 26, POST, purse - 32, HEAD, size=40 if p.wide else 34, stencil=True)
        self.load('actor', self.x1 + 16, POST + IH - 50, self.own - 32)

        x, w, name = self.x3, self.other, self.other - self.face - BAR
        self.person('partner_ch_info', x, w, True)
        p.text('partner_money_static', x + 108, POST + 78, name - 116, 48, size=30, stencil=True)
        with p.node('box_name', x + 18, POST, name - 30, HEAD):
            p.words('', 40 if p.wide else 30, 'text', stencil=True, complex_mode=1)
        p.leaf('box_picture', x + name + BAR, POST, self.face, HEAD)
        with p.node('takeall_button', x + 8, POST + IH - 62, w - 16, SLAB_H, hint='ui_st_take_all_hint'):
            p.leaf('window_name', text='takeall_button')
            p.leaf('shape', style='button_primary')
            p.leaf('text', text='ui_st_take_all', **p.font(24, True), align='c', vert_align='c')
            p.sign('auto_static', w - 16 - 142, 15, 24, 'weight', 'button_text')
            p.text('partner_weight', w - 16 - 110, 0, 104, SLAB_H, size=24, color='button_text', stencil=True)

        self.grid('dragdrop_bag', self.x1, GRID, self.own, 11)
        self.grid('dragdrop_deadbody_bag', x, GRID, w, 10)

        self.slab('trade_barter_button', self.x1, self.own, 'ui_st_barter', 'ui_st_barter_hint')
        self.slab('trade_sell_button', self.x1, self.own, 'ui_st_sell', 'ui_st_sell_hint')
        self.slab('trade_buy_button', x, w, 'ui_st_buy', 'ui_st_buy_hint')
        self.deal('right_delimiter', self.x1, self.own)
        self.deal('left_delimiter', x, w)
        self.grid('dragdrop_actor_trade', self.x1, TABLE + 6, self.own, 4, margin=8)
        self.grid('dragdrop_partner_trade', x, TABLE + 6, w, 4, margin=8)
        self.grid('dragdrop_actor_trade_bag', self.x1, REST, self.own, 5)
        self.grid('dragdrop_partner_bag', x, REST, w, 6)

        p.comment('The world beside the bag: a thing let go over it falls to the ground, the sign goes with it.')
        left, top, across, high = p.screen
        beside = left + across - self.x3
        cw = round(beside * U * p.kx)
        p.leaf('dragdrop_trash', self.x3, top, beside, high, cell_width=cw, cell_height=768, rows_num=1, cols_num=1, a=0)
        p.sign('trash_sign', 0, 0, 44, 'bin')

        self.worn_places()
        self.quick()
        self.belt()
        self.state()
        self.hint()
        self.info_places()
        y = p.H - POST - STRIP
        p.leaf('hint_strip', POST, y, self.x3 - 2 * POST, STRIP)
        p.leaf('hint_strip_wide', POST, y, p.W - 2 * POST, STRIP)

        p.comment('Before a technician: the grids that have a place here move to it, the others are not shown.')
        with p.node('workshop'):
            with p.node('frame', 0, 0, p.W, p.H):
                self.bench_frame()
            if p.wide:
                self.load('actor', self.x1 + 16, POST + RACK - 52, self.shelf - 32)
                self.bench_grid(68, 9, 4, GRID)
                p.comment('the row of tools over the grid: here it is narrower than over the bag')
                p.leaf('inventory_tools', self.x1 + (self.shelf - 612) / 2, POST + GRID - 54, 614, 44)
            else:
                p.text('actor_money_static', self.x1, POST, self.shelf, 118, size=30, align='c', stencil=True)
                self.load('actor', self.x1 + 12, POST + IH - 50, self.shelf - 24)
                p.comment('the row of tools has no room over so narrow a grid: it folds into this place')
                p.leaf('inventory_tools', self.x1 + (self.shelf - 174) / 2, POST + 132, 176, 132)
                self.bench_grid(32, 6, 6, 276)
            for name, bx, by, bw, bh, cell in self.rack()[0]:
                self.place(name, self.x1 + bx, by, bw, bh, cell, upright=p.wide and name in UPRIGHT, bench=True)

        with p.node('action_sounds'):
            for tag, sound in SOUNDS:
                p.leaf(tag, text='interface\\' + sound)

    def bench_grid(self, cell, cols, rows, y):
        cw, ch = self.cell(cell)
        across = self.back(cw * cols, True)
        extra = 0 if self.shelf - across < 2 * SCROLL else BAR
        self.p.leaf('dragdrop_bag', self.x1 + (self.shelf - across - (0 if extra else SCROLL)) / 2, POST + y, across + extra + SCROLL,
                    self.back(ch * rows, False), cell_width=cw, cell_height=ch, rows_num=rows, cols_num=cols)


def window(p):
    with p.aired():
        Window(p).write()


if __name__ == '__main__':
    nodes = [place[i] for place in PLACES.values() for i in range(4) if place[i]]
    layout.write('actor_menu.xml', window, keeps=nodes + [
        'main', 'left_background', 'frame', 'other_frame', 'workshop:frame', 'workshop:dragdrop_bag', 'hint_wnd:text', 'properties_box:list',
        'actor_ch_info:icon', 'partner_ch_info:icon', 'partner_ch_info:name_static', 'actor_money_static', 'partner_money_static',
        'actor_weight', 'actor_weight_bar', 'takeall_button:partner_weight', 'box_name', 'box_picture', 'dragdrop_bag',
        'dragdrop_deadbody_bag', 'dragdrop_actor_trade', 'dragdrop_actor_trade_bag', 'dragdrop_partner_trade', 'dragdrop_partner_bag',
        'dragdrop_trash', 'dragdrop_belt', 'dragdrop_quick_slots', 'trade_barter_button', 'trade_buy_button', 'trade_sell_button',
        'right_delimiter:trade_price', 'left_delimiter:trade_price', 'actor_state_info:health_state', 'hint_strip', 'action_sounds', 'info_places:trade', 'info_back'])
