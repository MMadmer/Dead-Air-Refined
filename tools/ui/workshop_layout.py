# Writes the windows of the workshop for 4:3 and 16:9 (configs\ui\ui_workshop_*.xml): what a kit makes, what it repairs,
# what a stove cooks, an artefact for a container, the name of a backpack left as a stash. dead_air_x64_workshop.script puts
# them in place of the windows of ui_itm_main.xml, whose nodes stay as they were for the scripts of mods.
#
#   python tools\ui\workshop_layout.py
import layout
from layout import BAR, POST, STRIP, U

W, H, LEFT = 1300, 836, 640      # a window and its left pane
BIG = 60                         # a button at the foot of a pane


def lengths(**px):
    """Attributes the window reads as lengths in units of height."""
    return {name: layout.num(v * U) for name, v in px.items()}


def marks(p, x, y, cell, cols, rows, tag='auto_static'):
    """The grid engraved on the glass under the cells."""
    with p.node(tag, x, y, cell * cols, cell * rows):
        p.leaf('shape', style='cell_grid', fraction=cols, every=rows)


def things(p, tag, x, y, wide, high, cols, rows, by_press=False):
    """Cells side by side, any number of them. What the focus chooses is lit; what a press chooses keeps a mark besides."""
    with p.node(tag, x, y, wide * cols + 4 / (U * p.kx), high * rows, **lengths(item_height=high), columns=cols, can_select=1,
                always_show_scroll=0, scroll_profile='thin', choose='press' if by_press else None):
        p.leaf('font', font='letterica18', color='$text')
        with p.node('item'):
            with p.node('shape', style='cell'):
                p.leaf('highlight', fill='$accent#21', frame='$text')
                p.leaf('checked', fill='$accent#21', **(dict(mark='low', mark_color='$accent', **lengths(mark_size=3)) if by_press else {}))


def thing(p, tag, x, y, w, h, most, margin=0, count=None, gain=False, wear=None):
    """A thing in the middle of its place; most: how high its cell is at the most."""
    with p.node(tag, x, y, w, h):
        p.leaf('picture', margin, margin, w - 2 * margin, h - 2 * margin, **lengths(cell=most))
        if wear:
            with p.node('wear', 14, h - 22, wear, 6, horz=1, min=0, max=1, pos=1):
                with p.node('background', 0, 0, wear, 6):
                    p.leaf('auto_static', 0, 0, wear, 6, shape='bar_track')
                with p.node('progress'):
                    p.leaf('shape', style='wear')
        if count:
            with p.node('count', w - 8 - 24, h - 30, 24, 22):
                p.leaf('shape', style='badge')
                p.words('', 20, 'text', 'c')
        if gain:
            with p.node('gain', 16, h - 32, w - 32, 22):
                p.leaf('shape', kind='ticks', fill='$good', every=5, **lengths(segment=9, gap=4))


def name(p, tag, x, y, w, h, size, align='c', **attrs):
    """The stencil name of the chosen thing, in as many lines as it takes."""
    with p.node(tag, x, y, w, h):
        p.words('', size, align=align, valign='c', stencil=True, complex_mode=1, **attrs)


def workbench(p, node, w=W, h=H, left=LEFT):
    """A window of two panes: what there is, what comes of it."""
    return p.window(node, w, h, '', posts=[POST + left], shade='sys_shade')


def act(p, tag, room, x, w, words, accel, main=True):
    p.button(tag, x, room.bottom - BIG - 18, w, words, h=BIG, style='button_primary' if main else 'button', accel=accel)


def craft(p):
    with workbench(p, 'form') as room:
        marks(p, room.x + 6, room.y + 41, 102, 6, 6)
        things(p, 'list', room.x + 6, room.y + 41, 102, 102, 6, 6)
        x, w = room.x + LEFT + POST, room.w - LEFT - POST
        thing(p, 'thing', x + 18, room.y + 18, w - 36, 288, 124, 14)
        name(p, 'name', x + 18, room.y + 310, w - 36, 72, 32)
        p.bar(x, room.y + 388, w)
        act(p, 'btn_ok', room, x + 18, w - 36, 'ui_st_inv_craft', 'ui_accept')
        # a part of what is made, as many side by side as there are; its name says whether it is there
        with p.node('parts', x + 18, room.y + 412, w - 36, 190):
            pass
    part = (W - LEFT - 3 * POST - 36) / 4
    with p.node('part', 0, 0, part, 190):
        thing(p, 'thing', 0, 0, part, 104, 92, 6)
        for tag, color in (('there', 'good'), ('missing', 'bad')):
            p.text(tag, 6, 110, part - 12, 78, size=19, color=color, align='c', wrap=True)
    thing(p, 'cell', 0, 0, 102, 102, 86, 9, count=True)


def repair(p):
    with workbench(p, 'form') as room:
        things(p, 'list', room.x + 20, room.y + 24, 300, 120, 2, 1, by_press=True)
        # a kit that repairs no fault has the room of their rows for its things, and suits are high
        things(p, 'list_long', room.x + 20, room.y + 42, 300, 120, 2, 2, by_press=True)
        things(p, 'list_tall', room.x + 20, room.y + 16, 200, 296, 3, 1, by_press=True)
        with p.node('rule_faults', room.x, room.y + 168, LEFT, BAR, shape='bar'):
            pass
        with p.node('list_condition', room.x + 4, room.y + 178, LEFT - 8, 144, **lengths(item_height=48), can_select=1,
                    always_show_scroll=0, scroll_profile='thin', choose='press'):
            p.leaf('font', font='letterica18', color='$text')
            p.leaf('item', shape='row')
        p.bar(room.x, room.y + 324, LEFT)
        marks(p, room.x + 8, room.y + 348, 156, 4, 2)
        things(p, 'list_parts', room.x + 8, room.y + 348, 156, 156, 4, 2, by_press=True)

        x, w = room.x + LEFT + POST, room.w - LEFT - POST
        thing(p, 'thing', x + 18, room.y + 18, w - 36, 430, 110)
        p.bar(x, room.y + 466, w)
        name(p, 'name', x + 24, room.y + 482, w - 24 - 28 - 190, 110, 40, 'l')
        p.head('caption_repair', x + w - 28 - 190, room.y + 482, 190, 110, size=70, color='good', align='r')
        act(p, 'btn_repair', room, x + 18, w - 36, 'ui_inv_repair', 'ui_action_1')
        # beside a kit that comes apart into single uses
        act(p, 'btn_repair_beside', room, x + 18, w - 294, 'ui_inv_repair', 'ui_action_1')
        act(p, 'btn_split', room, x + w - 266, 248, 'st_workshop_split', 'ui_action_2', main=False)
    thing(p, 'cell', 0, 0, 300, 120, 60, 0, wear=104)
    thing(p, 'cell_tall', 0, 0, 200, 296, 90, 8, wear=104)
    thing(p, 'part', 0, 0, 156, 156, 104, 9, count=True, gain=True)
    p.text('fault', 18, 0, LEFT - 60, 48, size=22)


def cooking(p):
    with workbench(p, 'form') as room:
        marks(p, room.x + 8, room.y + 20, 156, 4, 1, 'marks_fuel')
        p.sign('fuel_none', room.x + 8 + 36, room.y + 20 + 36, 84, 'flame', 'text_muted')
        things(p, 'list', room.x + 8, room.y + 20, 156, 156, 4, 1, by_press=True)
        with p.node('rule_fuel', room.x, room.y + 196, LEFT, BAR, shape='bar'):
            pass
        marks(p, room.x + 8, room.y + 218, 156, 4, 3, 'marks_parts')
        things(p, 'list_parts', room.x + 8, room.y + 218, 156, 156, 4, 3)
        # a kit that burns nothing has the whole pane for the meat
        marks(p, room.x + 8, room.y + 34, 208, 3, 3, 'marks_parts_only')
        things(p, 'list_parts_only', room.x + 8, room.y + 34, 208, 208, 3, 3)

        x, w = room.x + LEFT + POST, room.w - LEFT - POST
        ox, oy = x + 18, room.y + 18
        thing(p, 'stove', ox + 164, oy + 252, 320, 180, 160)
        thing(p, 'fuel', ox + 34, oy + 236, 110, 200, 100)
        thing(p, 'meat', ox + 224, oy + 20, 200, 180, 180)
        p.sign('flame', ox + 290, oy + 190, 68, 'flame', 'warn')
        thing(p, 'kit', ox + 60, oy + 278, w - 156, 180, 170)
        thing(p, 'kit_meat', ox + (w - 236) / 2, oy + 20, 200, 180, 180)
        p.sign('kit_flame', ox + (w - 104) / 2, oy + 206, 68, 'flame', 'warn')
        thing(p, 'stove_only', ox + 40, oy + 40, w - 116, room.h - 194, 200)
        name(p, 'name', x + 18, room.y + 510, w - 36, 72, 34)
        act(p, 'btn_cooking', room, x + 18, w - 294, 'ui_mm_apply', 'ui_action_1')
        act(p, 'btn_cooking_only', room, x + 18, w - 36, 'ui_mm_apply', 'ui_action_1')
        act(p, 'btn_remove', room, x + w - 266, 248, 'ui_mm_remove', 'ui_action_2', main=False)
    thing(p, 'cell', 0, 0, 156, 156, 72, 9, count=True)
    thing(p, 'part', 0, 0, 156, 156, 120, 9, count=True)
    thing(p, 'part_only', 0, 0, 208, 208, 160, 12, count=True)


def container(p):
    w, h, left = 1100, 648, 540
    with workbench(p, 'form', w, h, left) as room:
        marks(p, room.x + 21, room.y + 4, 166, 3, 3)
        things(p, 'list', room.x + 21, room.y + 4, 166, 166, 3, 3)
        x, w = room.x + left + POST, room.w - left - POST
        thing(p, 'container', x + 48, room.y + 38, 160, 280, 140)
        thing(p, 'thing', x + 238, room.y + 88, 230, 180, 180)
        name(p, 'name', x + 18, room.y + 346, w - 36, 72, 34)
        act(p, 'btn_ok', room, x + 18, w - 36, 'st_ui_place_art', 'ui_accept')
    thing(p, 'cell', 0, 0, 166, 166, 130, 9)


def stash(p):
    w, high = 800, 220
    with p.window('form', w, high + 2 * POST + STRIP + BAR, shade='sys_shade'):
        thing(p, 'thing', POST + 8, POST + 4, 204, high - 8, 102)
        with p.node('input', 246, POST + 34, w - 246 - POST - 24, 56, max_symb_count=64):
            p.leaf('shape', style='field')
            p.raw('<text font="%s" x="%s" align="l" vert_align="c" color="$text"/>' % (p.font(24, False), layout.num(14 * U * p.kx)))
        p.button('btn_ok', 246, POST + high - 90, w - 246 - POST - 24, 'st_workshop_done', h=56, style='button_primary', accel='gpSTART')


def main():
    for file, describe in (('craft', craft), ('repair', repair), ('cooking', cooking), ('container', container), ('stash', stash)):
        layout.write('ui_workshop_%s.xml' % file, describe)


if __name__ == '__main__':
    main()
