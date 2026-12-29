# The HUD: maingame.xml, zone_map.xml, motion_icon.xml, messages_window.xml, maingame_pda_msg.xml, ui_hud_aim.xml and
# ui_slot_hud.xml for 4:3 and _16 for 16:9. No plates: signs and words stand over the world with a thin shade of their own.
#
#   python tools\ui\hud_layout.py
import layout
from layout import U

EDGE_X, EDGE_Y = 44, 40    # from the edge of the screen
MAP = 172                  # across the round map
VITAL = 176                # a sign and its scale
NEWS_X, NEWS_STEP = 90, 50 # where the line of a piece of news begins; from one to the next
MEDICINES = (('psy', 'head'), ('radia', 'trefoil'), ('chem', 'biohazard'), ('wound', 'healed_drop'), ('weight', 'arm'),
             ('health', 'plus'), ('power', 'runner'), ('rad', 'dose_out'))
SCRIPT_SIGNS = (('drink', 'flask'), ('thirst', 'flask'), ('hunger', 'cutlery'), ('sleep', 'moon'), ('radiation', 'trefoil'),
                ('bloodloose', 'drop'), ('overweight', 'weight'), ('gunbroken', 'pistol'), ('helmetbroken', 'helmet'),
                ('armorbroken', 'shield'))
DIAL, SIGN = 60, 22        # the ring of the time that is left and the sign of the medicine in it, over the number
AWAY = 1200                # below the screen: a node a mod may bring back


def num4(v):
    return ('%.5f' % v).rstrip('0').rstrip('.')


def mark(p, tag, x, y, size, kind, color='$text', **attrs):
    """A sign of the HUD. Its colour is that of the texture, so that the game may change it."""
    with p.node(tag, x, y, size, size, **attrs):
        p.leaf('shape', style='hud_sign', kind=kind, fill='#FFFFFFFF')
        p.leaf('texture', color=color)


def vital(p, name, kind, y, high, color, bottom):
    with p.node('static_' + name, EDGE_X, bottom + y, VITAL, 20, fade=4, opacity=0.8):
        mark(p, 'sign', 0, 0, 20, kind, color)
    with p.node('progress_bar_' + name, 30, (20 - high) / 2, VITAL - 30, high, horz=1, min=0, max=100, pos=100):
        with p.node('progress', shape='hud_scale'):
            p.leaf('texture', color=color)


def weapon(p, right, bottom):
    wide, high = 320, 44
    p.leaf('static_weapon', right - wide, bottom - 38, wide, high, whole=1)
    p.text('static_cur_ammo', wide - 70, 0, 70, 30, size=30, align='r')
    mark(p, 'static_jammed', wide - 94, 6, 26, 'pistol', '$bad')
    with p.node('static_fire_mode', wide - 66 - 60, 14, 60, 14, signs=1):
        p.words('', 20, 'text_dim')
    p.leaf('static_wpn_icon', wide - 32, 5, 32, 32, cell=layout.num(32 * U), gap=layout.num(12 * U * p.kx))
    p.comment('how many there are of each kind and in the launcher: not shown')
    for node in ('static_fmj_ammo', 'static_ap_ammo', 'static_third_ammo', 'static_grenade'):
        p.text(node, 0, AWAY, 60, 24, size=20)


def maingame(p):
    right, bottom, middle = p.W - EDGE_X, p.H - EDGE_Y, p.W / 2
    p.comment('CUIMainIngameWnd. The signs of medicines that work stand together at the edge boosters_right of main, boosters_step apart; '
              'without them each has its own place')
    p.leaf('main', 0, 0, p.W, p.H, boosters_right=layout.num((right - (DIAL - SIGN) / 2) * U * p.kx), boosters_step=layout.num((DIAL + 12) * U * p.kx))

    p.comment('what can be done with the thing under the crosshair: its picture, the button and the sign of the act. quick_action: its '
              'middle and the size of a sign; key: of a key, gap: between them, apart: between two acts. quick_info: the words of a '
              'script there is no sign for')
    p.leaf('pick_up_item', middle - 60, bottom - 122 - 104, 120, 90)
    with p.node('quick_info', EDGE_X, bottom - 122, p.W - 2 * EDGE_X, 30, light_anim='ui_btn_hint', la_cyclic=0, la_texture=0,
                la_text=1, la_alpha=1):
        p.words('', 24, 'text', 'c', stencil=True, complex_mode=1)
    p.leaf('quick_action', middle - 15, bottom - 122, 30, 30, key=layout.num(26 * U), gap=layout.num(14 * U * p.kx),
           apart=layout.num(32 * U * p.kx))

    p.comment('service signs')
    p.leaf('icons_scroll_view', right - 30, EDGE_Y, 30, 300, right_ident=0, always_show_scroll=0, vert_interval=8)
    mark(p, 'invincible_static', 0, 0, 30, 'shield')

    p.comment('blood at the edges of sight; clean: how much of the way from the middle is free of it')
    p.leaf('indicator_bleeding', 0, 0, p.W, p.H, stretch=1, clean=0.42)
    p.comment('of these the body and the thing itself tell: not shown')
    for i, name in enumerate(('starvation', 'helmet_broken', 'outfit_broken', 'weapon_broken', 'overweight', 'radiation')):
        p.leaf('indicator_' + name, right - 40, AWAY + i * 50, 40, 40, stretch=1)

    p.comment('what a medicine does while it does it, and the time that is left; the sign blinks before the end')
    for name, kind in MEDICINES:
        with p.node('indicator_booster_' + name, right - (DIAL + SIGN) / 2, bottom - 58 - DIAL, SIGN, SIGN):
            p.leaf('shape', style='hud_sign', kind=kind, fill='#FFFFFFFF')
            p.leaf('texture', color='$text#E6')
            p.dial('time', (SIGN - DIAL) / 2, -10, DIAL, low=13)

    p.comment('What a script shows with a round sign of the game (ui_inGame2_circle_<name>_<green, yellow, orange, red>) by '
              'AddCustomStatic: it joins the row, the ring as full as it is bad. A sign without a node here stays as it was drawn')
    with p.node('script_signs'):
        for name, kind in SCRIPT_SIGNS:
            with p.node(name, right - (DIAL + SIGN) / 2, bottom - 68 - DIAL + (DIAL - SIGN) / 2, SIGN, SIGN):
                p.leaf('shape', style='hud_sign', kind=kind, fill='#FFFFFFFF')
                p.leaf('texture', color='$text')
                p.dial('time', (SIGN - DIAL) / 2, (SIGN - DIAL) / 2, DIAL)

    p.comment('nothing lights it any more')
    with p.node('flashing_icons'):
        mark(p, 'flashing_icon', right - 40, AWAY, 40, 'warning', type='pda')

    p.comment('the artefacts he wears, by the option hud_belt, beside the scales: the news stand above them; scale: of 50 units a cell')
    p.leaf('artefact_panel', EDGE_X + VITAL + 28, bottom - 36, 44 * 7, 34, by_option=1, cell_width=100, cell_height=layout.num(100 * p.kx),
           scale=num4(34 * U * p.kx / 50), indent=layout.num(10 * U * p.kx))

    p.comment('the quick slots: not shown')
    for i in range(4):
        with p.node('quick_slot%d' % i, EDGE_X + i * 60, AWAY, 50, 50, stretch=1):
            p.text('counter', 0, 28, 50, 22, size=18, align='r')
        p.text('quick_slot%d_text' % i, EDGE_X + i * 60, AWAY + 56, 50, 22, 'quick_use_str_%d' % (i + 1), size=18, align='c')

    p.comment('The tasks while the key is held, each under its mark; they are moved to the middle as they are wide. step: the first '
              'row under the name, as high as a row; about: the words of a task without steps')
    for node, size, texture in (('tasks_main', 32, 'Primary'), ('tasks_side', 28, 'Secondary')):
        with p.node(node, 270 if p.wide else 90, EDGE_Y, 1300, size + 4):
            p.words('', size, 'text', stencil=True)
            with p.node('sign', 216 if p.wide else 36, 0, size + 12, size + 12, stretch=1):
                p.leaf('texture', text='ui_inGame2_PDA_icon_%s_mission' % texture)
            p.text('about', 270 if p.wide else 90, 0, 760, 30, size=21, wrap=True, line=29)
            with p.node('step', 302 if p.wide else 122, 54, 1200, 34):
                p.words('', 22, 'text')
                p.leaf('sign', -32, 7, 20, 20)

    p.comment('CUIHudStatesWnd: health and strength at the lower left, seen when they change and when little is left (fade: for how '
              'many seconds), what is loaded at the lower right. static_weapon whole: its parts lie in it; static_fire_mode signs: '
              'the mode as cartridges; static_wpn_icon cell: how large a cell of the picture is, gap: to the number beside it')
    with p.node('hud_states', 0, 0, p.W, p.H):
        vital(p, 'health', 'heart', -38, 9, '$text', bottom)
        vital(p, 'stamina', 'runner', -14, 5, '$text_dim', bottom)
        weapon(p, right, bottom)
        p.comment('what an anomaly does: told by the picture of the world, not shown')
        for i, name in enumerate(('rad', 'fire', 'psi', 'acid')):
            p.leaf('indik_' + name, EDGE_X + i * 50, AWAY, 40, 40, stretch=1)


def zone_map(p):
    p.comment('CUIZoneMap. Places and sizes of level_frame and background are shares of the height of the screen, places inside of the '
              'background shares of its size. rim: how much of the way to the middle the edge of the map melts over; opacity: of the '
              'map; radius of the compass: how far from the middle its letter goes round')
    middle = (EDGE_X + MAP / 2, EDGE_Y + MAP / 2)
    share = lambda v: num4(v / 1080)
    ground = MAP + 120
    inside = lambda dx, dy: 'x="%s" y="%s"' % (num4(0.5 + dx / ground), num4(0.5 + dy / ground))
    with p.node('minimap'):
        p.raw('<level_frame x="%s" y="%s" width="%s" height="%s" stretch="1" alignment="c" rim="0.22" opacity="0.75"/>' % (
            num4(middle[0] * p.kx / 1080), share(middle[1]), share(MAP), share(MAP)))
        p.raw('<background width="%s" height="%s" alignment="c"/>' % (share(ground), share(ground)))
        size = lambda w, h: 'width="%s" height="%s"' % (layout.num(w * U * p.kx), layout.num(h * U))
        for tag, dx, dy, w, h, more in (('clock_wnd', 0, MAP / 2 + 17, 80, 22, ''), ('compass', 0, 0, 24, 24,
                                        ' radius="%s"' % layout.num((MAP / 2 - 9) * U))):
            p.raw('<%s %s %s alignment="c"%s>' % (tag, inside(dx, dy), size(w, h), more))
            p.raw('    <text %s color="$text" align="c" vert_align="c">%s</text>' % (
                p.raw_font(19, False), 'st_hud_north' if tag == 'compass' else ''))
            p.raw('</%s>' % tag)
        p.comment('the player: the middle is where he is')
        p.raw('<center width="4" height="4" alignment="c" stretch="1"><texture a="0">ui_minimap_point</texture></center>')
        p.comment('how many people are near: the map shows them')
        p.raw('<static_counter %s %s alignment="c">' % (inside(0, AWAY), size(24, 22)))
        p.raw('    <text_static width="24" height="22"><text align="c" %s color="$text"/></text_static>' % p.raw_font(19, False))
        p.raw('</static_counter>')


def motion_icon(p):
    p.comment('CUIMotionIcon. With the node window the map is round; rel_size: of the rings luminosity_progress and noise_progress '
              'round it. Neither is here: how well he is seen and heard the world tells')
    p.raw('<window rel_size="1" width="10" height="10" alignment="c"/>')


def messages(p):
    p.comment('CUIMessagesWindow: the newest is the lowest, the last there is room for stands at the middle of the screen')
    top, foot = p.H / 2, p.H - EDGE_Y - 50 + 3 / U
    p.leaf('sp_log_list', 0, top, 760 if p.wide else NEWS_X + EDGE_X + 520, foot - top, always_show_scroll=0,
           vert_interval=layout.num(NEWS_STEP * U - 42 * U - 3), inverse_dir=1)


def news(p):
    p.comment('A piece of news. one_line of the words: a picture, a sign on it, one line, of a thing or money; all other words stand '
              'whole in full_static, a message under when it came and who wrote it (time_static, caption_static). Without one_line '
              'it has the time, the caption and all the words. back_static: as wide as '
              'it is here behind the end of the words; mark_static: a mark of the map in place of the sign')
    x = EDGE_X
    p.leaf('back_static', -30, -6, 90, 54, shape='hud_news')
    p.leaf('icon_static', x, 0, 72, 42, stretch=1)
    p.leaf('sign_static', x + 57, 25, 20, 20)
    p.leaf('mark_static', x + 51, 18, 30, 30, stretch=1)
    w = 600 if p.wide else 520
    p.text('time_static', x + NEWS_X, 0, 60, 26, size=18, color='text_dim')
    p.head('caption_static', x + NEWS_X, 0, w, 26, size=22, color='accent')
    p.text('msg_static', x + NEWS_X, 0, w, 42, size=20, one_line=1)
    p.text('full_static', x + NEWS_X, 0, w, 42, size=20, wrap=True)


def aim(p):
    p.comment('CUIHudAim: under the crosshair the name of the one who can be spoken with and the distance (hud_info, '
              'hud_crosshair_dist); the name moves down by the height of the distance while both are seen')
    p.head('name', p.W / 2 - 300, p.H / 2 + 28, 600, 28, size=22, align='c')
    p.text('distance', p.W / 2 - 100, p.H / 2 + 20, 200, 22, size=18, align='c')


def slots(p):
    p.comment('for a slot_hud.script of a mod: the game draws the belt itself (maingame.xml, artefact_panel)')
    with p.node('static_slot_back', EDGE_X + VITAL + 28, p.H - EDGE_Y - 36, 5 * 44, 34):
        for i in range(5):
            with p.node('slot_%d' % (i + 1), i * 44, 0, 34, 34, stretch=1):
                p.leaf('texture', text='ui_hud_icon_artefact')


if __name__ == '__main__':
    states = ['hud_states:' + n for n in (
        'static_health', 'static_health:sign', 'static_stamina', 'static_stamina:sign', 'progress_bar_health',
        'progress_bar_health:progress', 'progress_bar_stamina', 'progress_bar_stamina:progress', 'static_weapon', 'static_cur_ammo',
        'static_fmj_ammo', 'static_ap_ammo', 'static_third_ammo', 'static_grenade', 'static_fire_mode', 'static_wpn_icon',
        'indik_rad', 'indik_fire', 'indik_psi', 'indik_acid')]
    layout.write('maingame.xml', maingame, keeps=[
        'main', 'quick_info', 'pick_up_item', 'icons_scroll_view', 'invincible_static', 'flashing_icons',
        'flashing_icons:flashing_icon', 'artefact_panel', 'hud_states', *states,
        *('indicator_' + name for name in ('bleeding', 'radiation', 'starvation', 'weapon_broken', 'helmet_broken', 'outfit_broken',
                                           'overweight')),
        *('indicator_booster_' + name for name, _ in MEDICINES), *('script_signs:' + name for name, _ in SCRIPT_SIGNS),
        *('quick_slot%d' % i for i in range(4)), *('quick_slot%d:counter' % i for i in range(4)),
        *('quick_slot%d_text' % i for i in range(4))])
    layout.write('zone_map.xml', zone_map, root='window', keeps=['minimap:' + n for n in (
        'level_frame', 'background', 'clock_wnd', 'compass', 'center', 'static_counter', 'static_counter:text_static')])
    layout.write('motion_icon.xml', motion_icon, root='window', keeps=['window'])
    layout.write('messages_window.xml', messages, root='window', keeps=['sp_log_list'])
    layout.write('maingame_pda_msg.xml', news, keeps=['icon_static', 'msg_static', 'full_static', 'time_static', 'caption_static'])
    layout.write('ui_hud_aim.xml', aim, keeps=['name', 'distance'])
    layout.write('ui_slot_hud.xml', slots, keeps=['static_slot_back'] + ['static_slot_back:slot_%d' % (i + 1) for i in range(5)])
