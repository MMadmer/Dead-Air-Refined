# Writes configs\ui\inventory_bench.xml (4:3) and inventory_bench_16.xml (16:9): the bench of a technician in the window of
# things (CUIInventoryUpgradeWnd). The schemes of the upgrades - the cells of a tree and where each sits on the thing - stay
# in inventory_upgrade.xml, which mods add to and replace.
#
#   python tools\ui\inventory_bench_layout.py
import layout
from actor_menu_layout import IH, Window
from layout import BAR, POST, U

RW = 494                         # the pane of the card
NW, NH = 164, 78                 # a node

# The large pictures of suits and helmets on their sheet: their sections name a set of tools instead.
SUITS = {
    'dolg_heavy_outfit': (0, 0, 301, 157), 'stalker_outfit': (317, 0, 302, 130), 'dolg_outfit': (0, 161, 302, 130),
    'specops_outfit': (318, 163, 303, 126), 'scientific_outfit': (646, 172, 285, 159), 'cs_outfit': (4, 304, 305, 131),
    'svoboda_heavy_outfit': (317, 308, 303, 127), 'military_outfit': (648, 353, 280, 145),
    'svoboda_light_outfit': (6, 455, 302, 117), 'exo_outfit': (334, 450, 303, 159), 'helm_respirator': (20, 619, 106, 149),
    'helm_tactic': (325, 619, 136, 143), 'helm_hardhat': (474, 619, 149, 143),
}

# The sign of a property is a pictogram of the theme; one without a sign here has the picture the game gives it.
SIGNS = {
    'prop_weight': 'weight', 'prop_weightoutfit': 'weight', 'prop_reliability': 'gear', 'prop_bullet_speed': 'bullet',
    'prop_ammo_size': 'cartridge', 'prop_rpm': 'gauge', 'prop_autofire': 'burst', 'prop_3xfire': 'burst',
    'prop_dispersion': 'crosshair', 'prop_inertion': 'hand', 'prop_grenade_launcher': 'grenade',
    'prop_underbarrel_slot': 'grenade', 'prop_scope': 'crosshair', 'prop_contrast': 'crosshair',
    'prop_autolockscope': 'crosshair', 'prop_autolock': 'crosshair', 'prop_nightvision': 'goggles',
    'prop_night_vision': 'goggles', 'prop_night_vision_2': 'goggles', 'prop_night_vision_3': 'goggles',
    'prop_armor': 'shield', 'prop_damage': 'claw', 'prop_durability': 'gear', 'prop_restore_bleeding': 'drop',
    'prop_restore_health': 'heart', 'prop_power': 'runner', 'prop_sprint': 'runner', 'prop_tonnage': 'pack',
    'prop_electro': 'bolt', 'prop_thermo': 'flame', 'prop_radio': 'trefoil', 'prop_chem': 'biohazard', 'prop_psy': 'psi',
    'prop_artefact': 'gem',
}


def units(**lengths):
    """Attributes the window reads as lengths in units of height."""
    return {name: layout.num(px * U) for name, px in lengths.items()}


def shape(p, tag, x, y, w, h, kind, **attrs):
    p.leaf(tag, x, y, w, h, kind=kind, **attrs)


def scale(p, x, y, w, h):
    p.leaf('scale', x, y, w, h, kind='ticks', fill='$good', line='$tick_off', every=5, **units(segment=7, gap=3))


def wrench(p, x, y):
    shape(p, 'wrench', x, y, 40, 40, 'wrench', fill='$text_dim', broken='$warn')


def tree(p, MW):
    lengths = units(side=20, margin=16, pair=8, gap_least=6, gap=13, gap_most=110, link_room=40, scroll_step=NH + 13)
    with p.node('tree', 0, 268 + POST, MW, IH - 268 - POST, **lengths):
        p.leaf('link', shape='post', **units(thickness=BAR))
        with p.node('thread', **units(thickness=2)):
            p.leaf('shape', fill='$accent')
        p.leaf('focus', shape='focus', **units(out=6))
        with p.node('node', 0, 0, NW, NH):
            with p.node('back'):
                p.leaf('shape', fill='#000000')
            p.leaf('post', 0, 0, POST, NH, shape='post')
            with p.node('lamp', 4, 8, 6, NH - 16):
                p.leaf('shape', fill='$inset', line='#000000', **units(border=1))
            with p.node('lamp_on'):
                p.leaf('shape', fill='$good', line='#000000', **units(border=1))
            # by the state: how much of the picture is seen over the black
            p.leaf('picture', POST, 0, NW - POST, NH, cut_left='0.111', cut='0.02', installed='#FFFFFF', free='#CCCCCC',
                   closed='#575757', taken='#2E2E2E', tools='#424242', money='#575757', refused='#424242', unknown='#424242')
            middle = POST + (NW - POST) / 2
            with p.node('cross', middle - 17, NH / 2 - 17, 34, 34):
                p.leaf('shape', kind='cross', fill='$text_dim', **units(border=4))
            with p.node('wrench'):
                p.leaf('shape', kind='wrench', fill='$text')
            p.leaf('kit', middle - 40, NH / 2 - 20, 80, 40)
            p.head('money', POST, 0, NW - POST, NH, size=30, align='c', color='negative')


def card(p, RX):
    w = 452
    high = IH - 596
    with p.node('card', RX, 496, RW, high, **units(gap_name=8, gap_words=14)):
        with p.node('rows', 18, 0, RW - 28, high, bar_width=layout.num(6 * U), vert_interval=0, right_ident=0, left_ident=0):
            p.leaf('track', fill='$panel_edge#66')
            p.leaf('thumb', fill='$accent_dim')
        p.head('name', 0, 0, w, 40, size=30, wrap=True)
        p.text('description', 0, 0, w, 27, size=20, color='text_dim', wrap=True)
        p.text('refusal', 0, 0, w, 27, size=20, color='negative', wrap=True)
        with p.node('effect', 0, 0, w, 84):
            p.leaf('good', color='$good')
            p.leaf('bad', color='$bad')
            p.leaf('plain', color='$text')
            p.leaf('icon', 0, 0, 64, 64, stretch=1)
            shape(p, 'more', 88, 14, 40, 40, 'upgrade', fill='$text')
            shape(p, 'less', 88, 14, 40, 40, 'upgrade', fill='$text', turn=2)
            p.leaf('comb', 156, 3, w - 156, 58, kind='ticks', line='$tick_off', most=50, every=5, **units(segment=14, gap=6))
            p.head('value', 156, 0, w - 156, 64, size=40)
            p.text('words', 88, 0, w - 88, 64, size=22, wrap=False, complex_mode=1)
        with p.node('signs'):
            p.comment('A node is named by its property (upgrades_properties.ltx) and holds any shapes.')
            with p.node('prop_recoil', 0, 0, 64, 64):
                for x in (0, 16):
                    with p.node('auto_static', x, 12, 36, 40):
                        p.leaf('shape', kind='chevron', turn=1, fill='$text', **units(border=7))
                with p.node('auto_static', 44, 25, 20, 14):
                    p.leaf('shape', fill='$text')
            for name, kind in SIGNS.items():
                with p.node(name, 0, 0, 64, 64):
                    p.sign('auto_static', 0, 0, 64, kind)


def technician(p, RX):
    with p.node('technician', RX, 0, RW, 300):
        p.leaf('portrait', 0, 0, RW, 300, stretch=1)
        p.leaf('glass', 0, 0, RW, 300, shape='portrait_frame')
        p.head('name', 20, 242, 380, 45, size=40)
        p.leaf('attitude', 420, 256, 18, 18, kind='box', fill='$warn', none='$text_dim', friend='$good', neutral='$warn',
               enemy='$negative', worst='$bad', **units(radius=9))
        p.leaf('faction', RW - 90, 210, 76, 76, stretch=1)


def bench(p):
    with p.aired():
        pane(p)

    p.comment('Large pictures of things whose own settings name none, by their sections, in pixels of the sheet.')
    with p.node('pictures'):
        for section, (x, y, w, h) in SUITS.items():
            p.leaf('thing', section=section, sheet='ui\\ui_actor_armor', x_=x, y_=y, width=w, height=h)


def pane(p):
    left = Window(p).shelf + 2 * POST
    BENCH = p.W - POST - left
    MW = BENCH - RW - POST          # the pane of the tree
    RX = MW + POST
    with p.node('bench', left, POST, BENCH, IH):
        p.comment('An empty bench: what may be laid on it, only just seen.')
        with p.node('open', 0, 0, BENCH, IH):
            p.leaf('thing', 40, 60, 620, 260, section='wpn_ak74', color='#FFFFFF21')
            p.leaf('thing', 60, 450, 1060, 460, section='stalker_outfit', color='#FFFFFF21')

        p.comment('A thing without upgrades: the thing and its wear.')
        with p.node('plain', 0, 0, BENCH, IH):
            p.leaf('picture', 24, 324, BENCH - 48, IH - 118 - 334, **units(cell=236))
            p.head('name', 22, 12, 640, 45, size=40)
            with p.node('work', 0, IH - 118, BENCH, 118):
                p.rail(0, 0, BENCH)
                wrench(p, 22, 46)
                scale(p, 84, 47, BENCH - 384 - 88, 38)
                p.text('percent', BENCH - 384, 47, 84, 38, size=28, align='r', stencil=True)
                p.button('btn_repair', BENCH - 264, 38, 248, 'ui_inv_repair', h=56, accel='ui_action_1')

        p.comment('The thing above its tree. `least`, `most` and `room` are heights of the pane of the picture.')
        with p.node('thing', 0, 0, MW, IH):
            p.leaf('picture', 19, 12, MW - 38, 244, **units(cell=122, head=60, low=12, least=198, room=268, most=460))
            p.head('name', 22, 12, MW - 38, 45, size=40)
            p.leaf('rail', 0, 268, MW, POST, shape='rail')
            p.leaf('lamp', fill='$good', looked='$accent', line='#000000', **units(border=2, radius=9, size=18))
            tree(p, MW)

        technician(p, RX)
        with p.node('work', RX, 300, RW, 180):
            p.rail(0, 0, RW)
            wrench(p, 18, 32)
            scale(p, 74, 34, RW - 92 - 84, 36)
            p.text('percent', RW - 98, 34, 80, 36, size=28, align='r', stencil=True)
            p.button('btn_repair', 16, 100, RW - 32, 'ui_inv_repair', h=56, accel='ui_action_1')
            p.bar(0, 172, RW)
        card(p, RX)
        with p.node('foot', RX, IH - 92, RW, 92):
            p.rail(0, 0, RW)
            p.head('price', 18, 14, 204, 78, size=40, enough='$text', short='$negative')
            p.button('btn_install', RW - 264, 24, 248, 'st_pad_upgrade', h=56, style='button_primary')
        with p.node('steel_whole', 0, 0, BENCH, IH):
            p.post(MW, 0, IH)
        with p.node('steel_joined', 0, 0, BENCH, IH):
            p.post(MW, 0, 300 + POST)
            p.rail(RX, 300, RW)

    with p.node('question', 0, 0, p.W, p.H):
        p.leaf('auto_static', POST, POST, p.W - 2 * POST, IH, shape='blocker')
        question(p, 'install', 620, 420)
        question(p, 'repair', 520, 420)


def question(p, tag, w, h):
    install = tag == 'install'
    foot_room = 104                                     # from the words to the lower edge
    with p.node(tag, (p.W - w) / 2, (p.H - h) / 2, w, h, **units(gap=10, foot_room=foot_room)):
        p.leaf('shadow', -11, -8, w + 22, h + 22, shape='shadow')
        p.leaf('case', 0, 0, w, h, shape='case_box')
        if install:
            p.leaf('picture', (w - 282) / 2, 36, 282, 150, stretch=1)
            p.text('words', 32, 204, w - 64, 30, size=22, color='text_dim', align='c', wrap=True)
            p.head('name', 32, 240, w - 64, 42, size=30, align='c', wrap=True)
        else:
            p.leaf('thing', 32, 32, w - 64, 164)
            p.head('words', 32, 214, w - 64, 42, size=30, align='c', wrap=True)
        p.text('note', 32, 290, w - 64, 27, size=20, color='text_dim', align='c', wrap=True)
        p.head('price', 32, 320, w - 64, 36, size=30, color='text_dim', align='c')
        each = (w - 86) / 2
        p.button('btn_yes', 38, h - 90, each, 'Btn_Yes', h=56)
        p.button('btn_no', 48 + each, h - 90, each, 'Btn_No', h=56, accel='ui_back')
        p.button('btn_ok', (w - 216) / 2, h - 90, 216, 'Btn_OK', h=56, accel='ui_back')


if __name__ == '__main__':
    keeps = [n if n.split(':')[0] in ('question', 'pictures') else 'bench:' + n for n in (
        'thing:picture', 'thing:name', 'thing:tree:node:picture', 'work:btn_repair', 'plain:work:btn_repair', 'card:rows',
        'card:effect:comb', 'foot:price', 'foot:btn_install', 'technician:portrait', 'question:install:btn_yes',
        'question:repair:btn_ok', 'pictures:thing')]
    layout.write('inventory_bench.xml', bench, keeps)
