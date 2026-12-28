# The card of a thing (CUIItemInfo): actor_menu_item.xml with af_params.xml and booster_params.xml in it, and the comparison of
# things (CUIItemCompare): actor_menu_compare.xml. Each for 4:3 and _16 for 16:9.
#
#   python tools\ui\item_cards_layout.py
import os

import layout
from inventory_bench_layout import SIGNS
from layout import BAR, HEAD, POST, STRIP, U, num

CARD, PAD = 432, 22  # of a card over a cell; the view stretches it to the place it is put into
INNER = CARD - 2 * PAD
SIGN, SCALE = 24, 34  # the side of a sign, and where its scale begins
TICKS = dict(segment=num(5 * U), gap=num(2 * U))


def across(p, v):
    return num(v * U * p.kx)


def rule(p, tag, y, w=INNER):
    p.leaf(tag, 0, y, w, 1.5, shape='tooltip_rule')


def shape(p, tag, x, y, w, h, kind, color='text_dim'):
    with p.node(tag, x, y, w, h):
        p.leaf('shape', kind=kind, fill='$' + color)


def scale(p, tag, x, y, w, h=16):
    with p.node(tag, x, y, w, h, horz=1):
        for part, style in (('progress', 'tip_bar_fill'), ('background', 'tip_bar_track')):
            with p.node(part):
                p.leaf('shape', style=style)
        p.leaf('color_less', color='$bad')
        p.leaf('color_more', color='$good')


# ---- the parts of a card
WEAPON = (('condition', 'wrench'), ('reliability', 'gear'), ('accuracy', 'crosshair'), ('handling', 'hand'), ('damage', 'burst'), ('rpm', 'gauge'))
GUARDS = (('burn', 'flame'), ('shock', 'bolt'), ('chemical_burn', 'biohazard'), ('radiation', 'trefoil'), ('telepatic', 'psi'),
          ('strike', 'impact'), ('wound', 'claw'), ('explosion', 'burst'), ('fire_wound', 'shield'))
COLUMN = (INNER - PAD) / 2


def scales(p):
    return dict(columns=2, column_gap=across(p, PAD), row_step=num(36 * U), rows_top=num(20 * U))


def weapon(p):
    p.comment('A weapon. The rows flow in the order the weapon gives them; one without a node here is not shown. pale: how much '
              'is seen of the rounds that are not loaded, of 255.')
    with p.node('wpn_params', 0, 0, INNER, 200, **scales(p)):
        rule(p, 'prop_line', 4)
        for name, kind in WEAPON:
            shape(p, 'static_' + name, 0, 1, SIGN, SIGN, kind)
            scale(p, 'progress_' + name, SCALE, 5, COLUMN - SCALE)
        with p.node('ammo', 0, 6, INNER, 60, cell_width=across(p, 44), cell_height=num(44 * U), gap=across(p, 14), line_gap=num(14 * U),
                    magazine_least=across(p, 150), pale=102):
            p.leaf('loaded', 0, 46, 88, 3, fill='$accent')
            p.leaf('magazine', 0, 0, 150, 22, kind='ticks', fill='$tip_bar', line='$tick_off')
        with p.node('faults', 0, 0, INNER, 32):
            shape(p, 'sign', 0, 5, 22, 22, 'wrench', 'negative')
            p.text('words', SCALE, 4, INNER - SCALE, 24, size=19, color='negative', wrap=True)


def worn(p):
    p.comment('A suit or a helmet: the same scales. A row with a text node writes its name as well.')
    with p.node('outfit_info', 0, 0, INNER, 200, **scales(p)):
        rule(p, 'prop_line', 4)
        shape(p, 'static_condition', 0, 1, SIGN, SIGN, 'wrench')
        scale(p, 'progress_condition', SCALE, 5, COLUMN - SCALE)
        for name, kind in GUARDS:
            with p.node(name + '_immunity', 0, 1, SIGN, SIGN):
                p.leaf('shape', kind=kind, fill='$text_dim')
                scale(p, 'progress_immunity', SCALE, 5, COLUMN - SCALE)


def plain(p):
    p.comment('Whatever else wears out.')
    with p.node('condition_params', 0, 0, INNER, 60, **scales(p)):
        rule(p, 'prop_line', 4)
        shape(p, 'caption', 0, 1, SIGN, SIGN, 'wrench')
        scale(p, 'progress_state', SCALE, 5, COLUMN - SCALE)


def flow(p):
    return dict(flow=1, row_step=num(34 * U), gap=across(p, 28), rows_top=num(20 * U), bottom=num(2 * U))


def improved(p):
    p.comment('What upgrades gave the thing.')
    with p.node('upgrade_info'):
        with p.node('properties', 0, 0, INNER, 28, **flow(p)):
            rule(p, 'upgr_line', 4)
            p.leaf('icon', 0, 1, SIGN, SIGN)
            p.text('text', 30, 0, 120, 28, size=22)
            p.comment('The sign of a property (upgrades_properties.ltx); one that is not here keeps its texture.')
            with p.node('signs'):
                for name, kind in {'prop_recoil': 'impact', **SIGNS}.items():
                    p.leaf(name, kind=kind, fill='$text_dim')


def story(p):
    p.comment('The description: its words, and each list of it after the sign that stands for the heading.')
    with p.node('story', 0, 0, INNER, 60, rows_top=num(18 * U), words_gap=num(10 * U), note_gap=num(8 * U)):
        rule(p, 'prop_line', 2)
        p.text('words', 0, 0, INNER, 24, size=19, color='text_dim', wrap=True)
        with p.node('note', 0, 0, INNER, 24):
            p.leaf('sign', 0, 1, 22, 22, kind='shield', fill='$text_muted')
            p.text('words', SCALE, 0, INNER - SCALE, 24, size=19, color='text_dim', wrap=True)


def card(p):
    p.comment('It is as high as what it tells; what the screen does not hold scrolls. delay: how long the cursor stands on a cell '
              'first, in milliseconds. bottom: what is left under the last line.')
    p.leaf('main_frame', 10, 422, CARD, 240, delay=810, bottom=num(8 * U), least=num(56 * U))
    with p.node('background_frame', 0, 0, CARD, 240):
        p.leaf('shape', style='tooltip')
    p.comment('in_row: the weight and the price stand in the line of the name, part_gap apart, and under it when the line is short.')
    with p.node('static_name', PAD, 14, INNER, 40, in_row=1, part_gap=across(p, 24)):
        p.words(size=30, stencil=True, valign='t', complex_mode=1)
    with p.node('static_weight_sign', CARD - PAD - 90, 22, 21, 21, gap=across(p, 8)):
        p.leaf('shape', kind='weight', fill='$text_dim')
    p.text('static_weight', CARD - PAD - 62, 20, 62, 26, size=21)
    p.text('static_cost', CARD - PAD - 160, 20, 70, 26, size=21)
    p.text('static_no_trade', PAD, 60, INNER, 24, size=19, color='negative', wrap=True)
    p.comment('The parts below stand in it one under another; its bar lies beside them, in the margin of the card.')
    with p.node('descr_list', PAD, 60, INNER + 14, 160, always_show_scroll=0, fit_to_height=1, scroll_profile='thin',
                left_ident=across(p, 14)):
        p.leaf('font', **p.font(19, False), color='$text_dim')
    weapon(p)
    worn(p)
    plain(p)
    p.out += ['#include "ui\\%s%s.xml"' % (name, '_16' if p.wide else '') for name in ('af_params', 'booster_params')]
    improved(p)
    story(p)


# ---- the numbers of an artefact and of what is eaten, drunk or injected
def facts(p, tag, rows, words):
    p.comment(words)
    with p.node(tag, 0, 0, INNER, 60, **flow(p)):
        rule(p, 'prop_line', 4)
        for name, kind, magnitude, unit, more in rows:
            with p.node(name, 0, 0, 140, 28):
                shape(p, 'caption', 0, 1, SIGN, SIGN, kind)
                if magnitude:
                    p.text('value', 30, 0, 110, 28, size=22, magnitude=magnitude, unit_str=unit, **more)


WORTH = (
    ('condition', 'wrench', 100, 'st_perc', dict(show_sign=0)),
    ('health_restore_speed', 'heart', 60000, 'st_perc_min', {}),
    ('satiety_restore_speed', 'cutlery', 20000, 'st_kcal_sec', {}),
    ('power_restore_speed', 'runner', 10000, 'st_perc', {}),
    ('bleeding_restore_speed', 'drop', 60000, 'st_ml_min', {}),
    ('radiation_restore_speed', 'trefoil', 6000000, 'st_msv_sec', {}),
    ('burn_immunity', 'flame', 1000, 'st_perc', {}),
    ('shock_immunity', 'bolt', 1000, 'st_perc', {}),
    ('chemical_burn_immunity', 'biohazard', 1000, 'st_perc', {}),
    ('radiation_immunity', 'trefoil', 1000, 'st_perc', {}),
    ('telepatic_immunity', 'psi', 1000, 'st_perc', {}),
    ('strike_immunity', 'impact', 100, 'st_perc', {}),
    ('wound_immunity', 'claw', 1000, 'st_perc', {}),
    ('explosion_immunity', 'burst', 100, 'st_perc', {}),
    ('fire_wound_immunity', 'shield', 200, 'st_perc', {}),
    ('additional_weight', 'weight', 1, 'st_kg', dict(decimals=1)),
)
EFFECT = (
    ('boost_health_restore', 'heart', 60000, 'st_perc_min', {}),
    ('boost_power_restore', 'runner', 100000, 'st_microg', {}),
    ('boost_radiation_restore', 'trefoil', 6000000, 'st_msv_sec', {}),
    ('boost_bleeding_restore', 'drop', 150000, 'st_ml_min', dict(show_sign=0)),
    ('boost_max_weight', 'weight', 1, 'st_kg', {}),
    ('boost_radiation_protection', 'trefoil', 12000, 'st_msv', {}),
    ('boost_telepat_protection', 'psi', 100, 'st_mt', {}),
    ('boost_chemburn_protection', 'biohazard', 100, 'st_perc', {}),
    ('boost_burn_immunity', 'flame', 300, 'st_kw_m2', {}),
    ('boost_shock_immunity', 'bolt', 480, 'st_v', {}),
    ('boost_radiation_immunity', 'trefoil', 3000, 'st_msv', {}),
    ('boost_telepat_immunity', 'psi', 300, 'st_mt', {}),
    ('boost_chemburn_immunity', 'biohazard', 380000, 'st_perc', {}),
    ('boost_satiety', 'cutlery', 1000, 'st_item_kcal', {}),
    ('boost_bleeding', 'drop', 1250, 'st_ml_min', dict(show_sign=0)),
    ('boost_radiation', 'trefoil', 10000, 'st_msv', {}),
    ('boost_anabiotic', 'moon', None, None, {}),
    ('boost_time', 'clock', 1, 'st_cmp_unit_sec', dict(show_sign=0)),
)


def write_part(tag, *given):
    """A file the layout of the card includes: its root is the node itself."""
    for wide in (False, True):
        p = layout.Page(wide)
        p.depth = 0
        facts(p, tag, *given)
        name = tag + ('_16' if wide else '') + '.xml'
        with open(os.path.join(layout.ROOT, name), 'w', encoding='utf-8', newline='\n') as f:
            f.write('<?xml version="1.0" encoding="utf-8"?>\n<!-- Written by tools\\ui\\%s: change it there. -->\n%s\n' %
                    (os.path.basename(__file__), '\n'.join(p.out)))


# ---- the comparison
ROWS, ROW = 9, 46
ZONE, CROWN = 170, 266  # of the pictures; with the names and the scores under them
TOP = POST + HEAD + BAR
FIRST = TOP + CROWN + BAR + 10
FOOT = BAR + STRIP + POST
HIGH = FIRST + ROWS * ROW + 10 + FOOT


def comparison(p):
    w = 1580 if p.wide else 1412
    p.comment('Drawn for so many rows as it says; the window is lower when there are fewer and wider, up to width_most, when the '
              'columns would be narrower than column_width. A piece says what follows: grow and move, by x and y. label_width: the least '
              'one of the names of the rows, label_gap what is left after the longest. gap: at the sides of what stands in a column, '
              'gap_narrow in one of the width narrow or less. The weights are configs\\dead_air_x64_item_compare.ltx.')
    with p.node('compare_window', 0, 0, p.W, p.H, rows=ROWS, width_most=across(p, p.W - 28), column_width=across(p, 196),
                label_width=across(p, 250), label_gap=across(p, 44), gap=across(p, 24), gap_narrow=across(p, 10), narrow=across(p, 260),
                best='$good'):
        p.leaf('shade', 0, 0, p.W, p.H, shape='compare_shade')
        with p.node('board', (p.W - w) / 2, (p.H - HIGH) / 2, w, HIGH):
            in_ = w - 2 * POST
            for x, y, width, height, look, grow, move in (
                    (-11, -8, w + 22, HIGH + 22, 'shadow', 'xy', None), (0, 0, w, HIGH, 'case', 'xy', None),
                    (POST, POST, in_, HEAD, 'net', 'x', None), (POST, POST + HEAD, in_, BAR, 'bar', 'x', None),
                    (POST, TOP + CROWN, in_, BAR, 'bar', 'x', None), (POST, HIGH - POST - STRIP, in_, STRIP, 'strip', 'x', 'y'),
                    (0, HIGH - FOOT, w, BAR, 'bar', 'x', 'y'), (0, 0, w, POST, 'post', 'x', None), (0, HIGH - POST, w, POST, 'post', 'x', 'y'),
                    (0, 0, POST, HIGH, 'post', 'y', None), (w - POST, 0, POST, HIGH, 'post', 'y', 'x')):
                p.leaf('piece', x, y, width, height, shape=look, grow=grow, move=move)
            p.comment('the column of the best one')
            p.leaf('column_winner', 0, TOP, 300, HIGH - FOOT - TOP, fill='$accent#1A', grow='y')
            with p.node('tabs', POST + 56, POST + 7, 400, layout.TAB, accelerators=1):
                for i, (tag, words) in enumerate((('use', 'st_cmp_profile_use'), ('sale', 'st_cmp_profile_sale'))):
                    p.button('button', i * 200, 0, 200, words, h=layout.TAB, style='tab', id=tag)

            p.comment('What a column is made of: x and width are its own, y and height are of here. cell: how high a cell of the '
                      'bag is at the most in a picture.')
            p.leaf('picture', 0, TOP + 10, 100, ZONE - 10, cell=num(84 * U))
            p.head('name', 0, TOP + ZONE + 4, 300, 54, size=28, align='c')
            p.head('name_narrow', 0, TOP + ZONE + 4, 196, 54, size=22, align='c')
            p.leaf('score', 0, TOP + CROWN - 34, 300, 20, kind='ticks', fill='$text_muted', line='$tick_off', segment=num(6 * U), gap=num(3 * U), every=5)

            p.leaf('list', POST, FIRST, in_, ROWS * ROW, grow='xy', always_show_scroll=0, right_ident=across(p, 6), bar_width=across(p, layout.SCROLL))
            p.comment('A row: its name, and in each column a scale or, under the cursor, the number.')
            with p.node('row', 6, 0, in_ - 12, ROW, shape='row'):
                p.text('label', 16, 0, 250, ROW, size=21, color='text_dim')
                p.text('label_lit', 16, 0, 250, ROW, size=21)
                p.leaf('bar', 0, ROW / 2 - 7, 100, 14, kind='ticks', fill='$tip_bar', line='$tick_off', **TICKS)
                p.text('value', 0, 0, 100, ROW, size=22, align='c')
            p.leaf('hint_strip', POST, HIGH - POST - STRIP, in_, STRIP, grow='x', move='y')


if __name__ == '__main__':
    layout.write('actor_menu_item.xml', card, keeps=[
        'main_frame', 'background_frame', 'static_name', 'static_weight', 'static_cost', 'static_no_trade', 'descr_list:font',
        'wpn_params:prop_line', 'outfit_info:prop_line', 'upgrade_info:properties:icon', 'upgrade_info:properties:text'])
    write_part('af_params', WORTH, 'What an artefact, a container or a backpack does to who wears it: a sign and a number each. magnitude turns '
               'the value of the section into the unit.')
    write_part('booster_params', EFFECT, 'What a medicine or a meal does: a sign and a number each. magnitude turns the value of the section '
               'into the unit.')
    layout.write('actor_menu_compare.xml', comparison, keeps=['compare_window'])
