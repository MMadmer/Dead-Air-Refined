# What scripts, quests and the engine put over the world by a name (AddCustomStatic, CUINotice): ui_custom_msgs.xml for 4:3
# and _16 for 16:9.
#
#   python tools\ui\custom_msgs_layout.py
import layout

EDGE_X, EDGE_Y = 44, 40    # from the edge of the screen
CAPTION_FOOT = 869         # where the last line of a caption ends
CAPTION_FOOT_LOW = 1023    # the same between the strips of a film
HEALTH = 360               # how long the bar of an enemy's health is
STRIP = 132                # of those strips
MASKS = (('gas', 'gas'), ('kill', 'merc'), ('sci', 'sci'), ('mil', 'mil'), ('exo', 'exo'))
WEAR = ('blue', 'green', 'yellow', 'red', 'red2', 'red3')
BREATH = (('1', '1'), ('2', '2'), ('3', '5'), ('4', '3'))
WATER = (0, 32, 64, 96, 112, 128, 160, 192, 224, 255)
TRIANGLES = (('rad', 'Radiation', 30, 24), ('acid', 'Biological', 165, 132), ('psi', 'Psy', 120, 96))
PLAIN_CAPTIONS = ('closecaption_1', 'closecaption_2', 'closecaption_3', 'closecaption_4', 'cs_subtitles_npc', 'cs_subtitles_actor',
                  'cs_subtitles')
SIGNED_CAPTIONS = (('closecaption_6', 'sound'), ('closecaption_9', 'sound'), ('cs_subtitles_object', 'radio'))
ANSWERS = (
    ('combat_attack', 'swords', None), ('combat_defend', 'shield', None), ('combat_ignore', 'hand', None),
    ('move_wait', 'stand', None), ('move_follow', 'runner', None), ('move_point', 'pin', None),
    ('stealth_on', 'crouch', 'check'), ('stealth_off', 'crouch', 'cross'),
    ('looting_on', 'search', 'check'), ('looting_off', 'search', 'cross'),
    ('stash_made', 'stash', 'check'), ('stash_refused', 'stash', 'cross'),
    ('leave_refused', 'exit', 'cross'), ('loot_nothing', 'paw', 'cross'))
LINES = ('search', 'check', 'cross', 'swords')  # signs drawn by a line

# The words of the original's test windows and of a game of many: nothing of ours shows them.
AS_BEFORE = '''
<debug_info x="10" y="160" width="1024" height="768" la_text="1" la_alpha="1" complex_mode="1"><text font="arial_14" color="$text"/></debug_info>
<cs_debug x="450" y="20" width="300" height="100" la_text="1" la_alpha="1" complex_mode="1"><text font="letterica16" color="$text" align="l"/></cs_debug>
<cop_debug x="20" y="250" width="600" height="100" la_text="1" la_alpha="1" complex_mode="1"><text font="letterica16" color="$text" align="l"/></cop_debug>
<cop2_debug x="750" y="20" width="255" height="100" la_text="1" la_alpha="1" complex_mode="1"><text font="arial_14" color="$text" align="l"/></cop2_debug>
<cs_demo_play x="30" y="710" width="600" height="50"><text font="letterica18" color="$text" align="l"/></cs_demo_play>
<mp_timelimit x="100" y="77" width="824" height="30"><text font="graffiti19" color="$bad" align="c"/></mp_timelimit>
<mp_spetatormode x="100" y="115" width="824" height="30"><text font="graffiti19" color="$bad" align="c"/></mp_spetatormode>
<mp_spectator x="100" y="115" width="824" height="30"><text font="graffiti19" color="$text" align="c"/></mp_spectator>
<mp_pressjump x="100" y="729" width="824" height="30"><text font="graffiti19" color="$text" align="c"/></mp_pressjump>
<mp_pressbuy x="100" y="749" width="824" height="30"><text font="graffiti19" color="$text" align="c"/></mp_pressbuy>
<mp_round_result x="100" y="345" width="824" height="30"><text font="graffiti19" color="$text" align="c"/></mp_round_result>
<mp_force_respawn_time x="100" y="38" width="824" height="30"><text font="graffiti19" color="$text" align="c"/></mp_force_respawn_time>
<mp_demo_play x="0" y="195" width="824" height="30"><text font="graffiti19" color="$good"/></mp_demo_play>
<mp_warm_up x="100" y="75" width="824" height="30"><text font="graffiti19" color="$good" align="c"/></mp_warm_up>
<mp_ah_buy x="100" y="729" width="824" height="30"><text font="graffiti19" color="$warn" align="c"/></mp_ah_buy>
<mp_tdm_buy x="100" y="729" width="824" height="30"><text font="graffiti19" color="$warn" align="c"/></mp_tdm_buy>
'''


def picture(p, name, texture, alpha=None, place='x="0" y="0" width="1024" height="768"', more=''):
    p.raw('<%s %s stretch="1"%s><texture%s>%s</texture></%s>' % (
        name, place, more, '' if alpha is None else ' a="%d"' % alpha, texture, name))


def under(p, dx=14, dy=2):
    p.leaf('shade', -dx, -dy, 2 * dx, 2 * dy, shape='hud_news')


def told(p, tag, y, size=30, h=44, ttl=None, text='', color='text', w=None, **attrs):
    """A line of the game itself in the middle of the screen; a long one goes on in the next line."""
    w = min(1400, p.W - 2 * EDGE_X) if w is None else w
    with p.node(tag, (p.W - w) / 2, y, w, h, notice=1, ttl=ttl, **attrs):
        p.words(text, size, color, 'c', 't', stencil=True, complex_mode=1)
        under(p)


def count(p, tag):
    """A count of a script in the upper right corner."""
    with p.node(tag, p.W - EDGE_X - 400, EDGE_Y, 400, 48, notice=1):
        p.words('', 40, 'text', 'r', 't', stencil=True)
        p.leaf('shade', -54, -4, 68, 8, shape='hud_news')
        with p.node('sign', -40, 8, 30, 30, as_words=1):
            p.leaf('shape', style='hud_sign', kind='clock', fill='#FFFFFFFF')


def count_words(p, tag):
    with p.node(tag, p.W - EDGE_X - 600, EDGE_Y + 54, 600, 60, notice=1):
        p.words('', 20, 'text', 'r', 't', complex_mode=1)
        under(p)


def caption(p, tag, kind=None):
    w, h = 1000, 150
    with p.node(tag, (p.W - w) / 2, CAPTION_FOOT - h, w, h, caption=1):
        p.words('', 22, 'text', 'c', 'b', complex_mode=1)
        p.leaf('large', **p.font(30, False))
        p.leaf('huge', **p.font(40, False))
        under(p, 14 if kind is None else 40)
        with p.node('back', -22 if kind is None else -46, -8, 44 if kind is None else 68, 16):
            p.leaf('shape', fill='#000000D1', radius=2)
        if kind:
            with p.node('sign', -34, 3, 22, 22):
                p.leaf('shape', style='hud_sign', kind=kind, fill='$text_dim')
    p.raw('<%s_shadow x="0" y="0" width="8" height="8"><text font="letterica18" r="0" g="0" b="0" a="0"/></%s_shadow>' % (tag, tag))


def answer(p, name, kind, outcome):
    size, small = 48, 24
    with p.node('answer_' + name, (p.W - size) / 2, (p.H - size) / 2, size, size, notice=1, ttl=1.5):
        with p.node('auto_static', 0, 0, size, size):
            p.leaf('shape', style='hud_sign', kind=kind, border=3 if kind in LINES else None)
        if outcome:
            p.plain(46, 28, 20, 20, 'hud_haze')
            with p.node('auto_static', 44, 26, small, small):
                p.leaf('shape', style='hud_sign', kind=outcome, fill='$good' if outcome == 'check' else '$bad', border=2.4)


def messages(p):
    p.comment('What is put over the world by its name: AddCustomStatic(name) of a script, a quest, the engine. notice, caption, '
              'captions_down and the nodes shade, back, sign, large and huge are told of in src\\xrInterface\\Views\\Hud\\UINotice.h. ttl: '
              'seconds.')
    p.comment('the lines of the game: SetHudMsg writes into not_enough_money_mine')
    told(p, 'not_enough_money_mine', 141, h=132, text='st_not_enough_money')
    told(p, 'not_enough_money_other', 141, h=132, text='st_not_enough_money_npc')
    told(p, 'gun_jammed', 88, ttl=3, text='gun_jammed')
    told(p, 'can_use_weapon_now', 88, ttl=3, text='can_use_weapon_now')
    told(p, 'cant_walk', 690, 26, ttl=3, text='cant_walk')
    told(p, 'cant_walk_weight', 690, 26, ttl=3, text='cant_walk_weight')
    told(p, 'item_used', 984, 26, 36, ttl=3)
    told(p, 'game_saved', 1026, 26, 36, ttl=3)
    told(p, 'autosave', 1026, 26, 36, ttl=3, text='st_autosave')
    told(p, 'cs_psy_danger', 42, 26, 36)
    told(p, 'cs_radiation_danger', 72, 26, 36)
    told(p, 'cs_yantar_td', 281, 26, 72)
    told(p, 'text_on_screen_center', 422, 40, 96)
    told(p, 'shooting_get_ready', 422, 40, 96)
    told(p, 'shooting_counter', 30, 40, 60)
    told(p, 'main_task', 169, 40, 84)
    told(p, 'secondary_task', 253, 26, 84, color='text_dim')
    with p.node('cs_arena_kills', EDGE_X, 422, 800, 60, notice=1):
        p.words('', 40, 'text', 'l', 't', stencil=True, complex_mode=1)
        under(p)

    p.comment('counts; a script with a timer_id of its own gives its own node')
    for tag in ('hud_timer', 'crow_timer', 'shooting_timer'):
        count(p, tag)
    for tag in ('hud_timer_text', 'crow_timer_text'):
        count_words(p, tag)

    p.comment('answers in one sign: ui_notices.answer(name) of a script shows answer_name')
    for name, kind, outcome in ANSWERS:
        answer(p, name, kind, outcome)

    p.comment('captions (closecaption.script); a shadow was a second copy of the words, the shade is in the node itself now')
    for tag in PLAIN_CAPTIONS:
        caption(p, tag)
    for tag, kind in SIGNED_CAPTIONS:
        caption(p, tag, kind)

    p.comment('the strips of a film')
    with p.node('hud_borders', 0, 0, p.W, p.H, captions_down=layout.num((CAPTION_FOOT_LOW - CAPTION_FOOT) * layout.U)):
        for y in (0, p.H - STRIP):
            with p.node('auto_static', 0, y, p.W, STRIP):
                p.leaf('shape', fill='#000000')

    p.comment('what a man sees of his mask, his wounds, the blows of a mind')
    picture(p, 'blackscreen', 'intro\\intro_back')
    picture(p, 'sleep_001', 'car\\trabantnoise', place='x="20" y="20" width="984" height="728"')
    picture(p, 'controller_fx', 'act\\act_controller_hit')
    picture(p, 'controller_fx2', 'act\\act_controller_hit1')
    picture(p, 'monster_claws', 'controller\\controller_blood_01', place='x="512" y="384" width="512" height="512" alignment="c"',
            more=' heading="1" light_anim="monster_claws" la_alpha="1" la_cyclic="0" ttl="3"')
    for mask, file in MASKS:
        for i, wear in enumerate(WEAR):
            picture(p, 'hud_%s_%s' % (mask, wear), 'dinamic_hud\\hud_%s%d' % (file, i + 1))
    for i in range(1, 6):
        picture(p, 'hud_blood%d' % i, 'dinamic_hud\\blood%d' % i)
    for blur, file in BREATH:
        for i in range(1, 11):
            picture(p, 'hud_blur%s_%d' % (blur, i), 'dinamic_hud\\breath' + file, i * 255 // 10)
    for i, alpha in enumerate(WATER):
        picture(p, 'hud_water%d' % i, 'dinamic_hud\\water', alpha)
    for name, texture, x, x_wide in TRIANGLES:
        for color in ('green', 'yellow', 'orange', 'red'):
            for tail, at, w in (('', x, 37), ('_16', x_wide, 29)):
                picture(p, 'atm_indik_%s_%s%s' % (name, color, tail), 'ui_inGame2_triangle_%s_%s' % (texture, color),
                        place='x="%d" y="230" width="%d" height="33"' % (at, w))

    p.comment('the health of the one aimed at (ui_enemy_health.script puts its bar here)')
    with p.node('cs_enemy_health', (p.W - HEALTH) / 2, 30, HEALTH, 44, notice=1):
        p.words('', 22, 'text', 'c', 't')
        under(p)
    p.comment('a game of many, a demo, tests')
    for i, (alpha, ttl) in enumerate(((30, 10), (64, 8), (160, 8), (255, 8)), 1):
        with p.node('max_ping_warn_%d' % i, p.W / 2 - 240, 422, 480, 90, ttl=ttl):
            p.words('', 40, 'warn', 'l', 't', stencil=True)
            with p.node('auto_static', 240, 0, 240, 40):
                p.leaf('window_name', text='cur_num')
                p.words('', 40, 'warn', 'l', 't', stencil=True)
    for line in AS_BEFORE.strip().splitlines():
        p.raw(line)


def enemy_health(p):
    p.comment('the bar of cs_enemy_health of ui_custom_msgs.xml, counted from its corner')
    with p.node('enemy_health', 0, 32, HEALTH, 8, horz=1, min=0, max=100):
        p.leaf('progress', shape='bar_health')


KEEPS = ['hud_timer', 'hud_timer_text', 'cs_debug', 'cop_debug', 'cop2_debug', 'debug_info', 'sleep_001', 'controller_fx',
         'controller_fx2', 'monster_claws', 'main_task', 'secondary_task', 'cs_psy_danger', 'cs_radiation_danger', 'cs_demo_play',
         'cs_yantar_td', 'cs_arena_kills', 'game_saved', 'autosave', 'item_used', 'gun_jammed', 'can_use_weapon_now', 'cant_walk',
         'cant_walk_weight', 'not_enough_money_mine', 'not_enough_money_other', 'cs_enemy_health', 'crow_timer', 'crow_timer_text',
         'shooting_timer', 'shooting_counter', 'shooting_get_ready', 'text_on_screen_center', 'mp_timelimit', 'mp_spetatormode',
         'mp_spectator', 'mp_pressjump', 'mp_pressbuy', 'mp_round_result', 'mp_force_respawn_time', 'mp_demo_play', 'mp_warm_up',
         'mp_ah_buy', 'mp_tdm_buy', 'blackscreen', 'hud_borders'] + \
        [t + s for t in PLAIN_CAPTIONS + tuple(t for t, _ in SIGNED_CAPTIONS) for s in ('', '_shadow')] + \
        ['max_ping_warn_%d:auto_static' % i for i in range(1, 5)] + ['answer_' + a[0] for a in ANSWERS]

if __name__ == '__main__':
    layout.write('ui_custom_msgs.xml', messages, KEEPS, root='header', under_mods='nodes')
    layout.write('ui_enemy_health.xml', enemy_health, ['enemy_health:progress'], root='window')
