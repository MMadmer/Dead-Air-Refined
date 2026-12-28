# The PDA: the glass of the device with its tabs and the clock, the page that a jammed device shows, the sheet with the name
# of a mark, the drawn map and the page of the tasks: the followed task, the choices, the map with its buttons and the sheets
# over it. A page of another tool takes its place from here (glass, page).
#
#   python tools\ui\pda_layout.py
#
# The 4:3 files serve two: a screen of 4:3 and the device in the player's hands, whose glass alone is shown there
# (CUIPdaWnd::Narrow). What a page of the PDA lies in is counted from the corner of the glass.
import layout
from layout import BAR, HEAD, STRIP

GX, GY = 44, 38          # the glass in the body
TOP = 62                 # the row of the tabs
PY = TOP + BAR           # the first line of a page
SEAM = 2                 # between two tabs
TABS = (('eptTasks', 'pda_btn_quests'), ('eptRanking', 'pda_btn_ranking'), ('eptRelations', 'pda_btn_relations'),
        ('eptContacts', 'pda_btn_contacts'), ('eptEncyclopedia', 'pda_btn_encyclopedia'), ('eptLogs', 'pda_btn_logs'))


def glass(p):
    """The size of the glass."""
    return p.W - 2 * GX, p.H - 2 * GY


def page(p):
    """The place of a page on the glass: x, y, width, height."""
    w, h = glass(p)
    return 0, PY, w, h - PY - BAR - STRIP


def body(p):
    """The device round the glass: painted steel, darker guards at the corners, the rim the glass is sunk into."""
    w, h = glass(p)
    guard = 176
    p.plain(0, 0, p.W, GY, 'pda_body')
    p.plain(0, p.H - GY, p.W, GY, 'pda_body')
    p.plain(0, GY, GX, h, 'pda_body')
    p.plain(p.W - GX, GY, GX, h, 'pda_body')
    for x in (0, p.W - guard):
        p.plain(x, 0, guard, GY, 'pda_guard')
        p.plain(x, p.H - GY, guard, GY, 'pda_guard')
    for x in (0, p.W - GX):
        p.plain(x, GY, GX, guard - GY, 'pda_guard')
        p.plain(x, p.H - guard, GX, guard - GY, 'pda_guard')
    p.plain(0, 0, p.W, layout.POST, 'post')
    p.plain(0, p.H - layout.POST, p.W, layout.POST, 'post')
    p.post(0, 0, p.H)
    p.post(p.W - layout.POST, 0, p.H)
    rim = 5
    p.plain(GX - rim, GY - rim, w + 2 * rim, rim, 'pda_rim')
    p.plain(GX - rim, GY + h, w + 2 * rim, rim, 'pda_rim')
    p.plain(GX - rim, GY, rim, h, 'pda_rim')
    p.plain(GX + w, GY, rim, h, 'pda_rim')


def pda(p):
    w, h = glass(p)
    p.leaf('main', 0, 0, p.W, p.H)
    body(p)
    p.comment('background_static: the glass, all that the device in the hands shows; the pages lie in it')
    with p.node('background_static', GX, GY, w, h, shape='screen'):
        p.plain(0, 0, w, TOP, 'net')
        p.bar(0, TOP, w)
        p.bar(0, h - STRIP - BAR, w)
        p.plain(0, h - STRIP, w, STRIP, 'strip')
    p.comment('noice_static: over every page; its place is also that of a layout of a module with the whole screen')
    p.leaf('noice_static', GX, GY, w, h, shape='pda_glass')
    p.comment('module_page: of a layout of a module that has a tab, from the corner of the glass')
    p.leaf('module_page', *page(p))

    p.head('clock_wnd', GX + w - 188, GY + 3, 120, 32, size=28, align='r', color='screen_ink')
    p.text('clock_date_wnd', GX + w - 198, GY + 33, 130, 26, size=23, align='r', color='screen_ink')
    p.tool('close_button', GX + w - 54, GY + 9, 'cross', size=44, hint='pda_btn_close')
    p.leaf('hint_strip', GX, GY + h - STRIP, w, STRIP)

    left, right = 62, w - 240
    each = (right - left - SEAM * (len(TABS) - 1)) / len(TABS)
    with p.node('tab', GX + left, GY + 6, right - left, TOP - 6):
        for i, (tab, words) in enumerate(TABS):
            p.button('button', i * (each + SEAM), 0, each, words, h=TOP - 6, style='tab', size=26, id=tab, hint=words + '_hint')

    with p.node('hint_wnd', 0, 0, 330, 100):
        p.leaf('background', 0, 0, 330, 100, border=8, shape='tooltip')
        p.text('text', 18, 17, 294, 66, wrap=True, line=27)


def disabled(p):
    """What a jammed device has in place of a page: an empty glass, the noise lies over it (CUIPdaNoise)."""
    p.leaf('frame1', *page(p), shape='screen')


# ---- the map

NAV = (('ui_map_btn_legend', 'list'), ('ui_map_btn_up', 'up'), ('ui_map_btn_zoom_in', 'plus'),
       ('ui_map_btn_left', 'left'), ('ui_map_btn_center', 'pin'), ('ui_map_btn_right', 'right'),
       ('ui_map_btn_zoom_out', 'minus'), ('ui_map_btn_down', 'down'), ('ui_map_btn_zmreset', 'all'))
NAV_SIZE, NAV_STEP, NAV_AWAY = 52, 56, 14
NAV_BLOCK = 3 * NAV_STEP + 12
LEGEND_W, LEGEND_ROW = 366, 40
# The marks of map_spots.xml with their own colours.
LEGEND = (('ui_inGame2_PDA_icon_Primary_mission', 32, {}, 'st_ui_pda_legend_main_task'),
          ('ui_inGame2_PDA_icon_Secondary_mission', 32, {}, 'st_ui_pda_legend_additional_task'),
          ('ui_inGame2_PDA_icon_secret', 32, {}, 'st_ui_pda_legend_secrets'),
          ('ui_inGame2_PDA_icon_location_legend', 32, {}, 'st_pda_legend_anomaly'),
          ('ui_inGame2_PDA_icon_Stalker_Trader', 32, {'color': 'pda_blue'}, 'st_ui_pda_legend_trader'),
          ('ui_inGame2_PDA_icon_Stalker_guide', 32, {'color': 'pda_blue'}, 'st_ui_pda_legend_scout'),
          ('ui_inGame2_PDA_icon_Stalker_machanik', 32, {'color': 'pda_blue'}, 'st_ui_pda_legend_mechanic'),
          ('ui_inGame2_PDA_icon_Stalker_Medic', 32, {'color': 'pda_blue'}, 'st_ui_pda_legend_medic'),
          ('ui_pda2_squad_leader', 20, {}, 'st_ui_pda_legend_squad'),
          ('ui_inGame2_PDA_icon_Actor_Box', 32, {'color': 'pda_blue'}, 'st_ui_pda_actor_box'),
          ('ui_inGame2_PDA_icon_Place_to_rest', 32, {'color': 'pda_blue'}, 'st_ui_pda_sleep_place'),
          ('ui_pda2_exit_point', 28, {'r': 10, 'g': 250, 'b': 250}, 'st_pda_legend_way'))


def nav_sign(p, size, sign):
    """A sign of boxes and chevrons, which every button of the map is made of."""
    def box(x, y, w, h):
        with p.node('auto_static', x * size, y * size, w * size, h * size):
            p.leaf('shape', fill='$text')
    turns = {'down': 0, 'left': 1, 'up': 2, 'right': 3}
    if sign in turns:
        with p.node('auto_static', size * .3, size * .3, size * .4, size * .4):
            p.leaf('shape', kind='chevron', fill='$text', border=2.6, turn=turns[sign])
    elif sign == 'list':
        for y in (.3, .47, .64):
            box(.24, y, .08, .08)
            box(.38, y, .38, .08)
    elif sign in ('plus', 'minus'):
        box(.27, .47, .46, .06)
        if sign == 'plus':
            box(.47, .27, .06, .2)
            box(.47, .53, .06, .2)
    elif sign == 'all':
        for x in (.25, .59):
            for y in (.25, .7):
                box(x, y, .16, .05)
        for x in (.25, .7):
            for y in (.25, .59):
                box(x, y, .05, .16)
    else:
        with p.node('auto_static', size * .24, size * .24, size * .52, size * .52):
            p.leaf('shape', kind=sign, fill='$text')


def map_window(p, x, y, w, h, tag='map_wnd'):
    """The map with its nine buttons and the card of the mark under the cursor. x, y: on the page."""
    with p.node(tag, scroll_enable=0, map_move_step=11):
        p.leaf('main_wnd', x, y, w, h)
        p.leaf('level_frame', 0, 0, w, h)
        p.comment('level_name: the width is the room the shade has beside the words')
        with p.node('level_name', 0, 0, 24, 30, shape='pda_level_name'):
            p.words(size=24, stencil=True, align='c', color='screen_ink')
        with p.node('map_hint_item', 0, 0, 560, 200, margin=layout.num(16 * layout.U), shape='tooltip'):
            p.text('simple_text', 18, 16, 524, 40, size=21, wrap=True)
            p.leaf('t_icon', 16, 16, 124, 88, stretch=1)
            p.text('t_caption', 158, 16, 384, 28, size=22, wrap=True)
            p.text('t_time', 158, 48, 384, 24, size=20, color='text_dim')
            p.text('t_time_rem', 158, 74, 384, 24, size=20, color='text_dim')
            p.text('t_hint_text', 18, 116, 524, 60, size=21, wrap=True)
    # At the root of the file, where a layout always had them; the engine puts them into the map.
    with p.node('btn_nav_parent', w - NAV_AWAY - NAV_BLOCK, h - NAV_AWAY - NAV_BLOCK, NAV_BLOCK, NAV_BLOCK, shape='pda_tools'):
        for i, (hint, sign) in enumerate(NAV):
            at = 8 + i % 3 * NAV_STEP, 8 + i // 3 * NAV_STEP
            with p.node('btn_nav_%d' % i, *at, NAV_SIZE, NAV_SIZE, hint=hint):
                p.leaf('shape', style='tool_button')
                nav_sign(p, NAV_SIZE, sign)


def map_legend(p, w, h, tag='map_legend_wnd'):
    """What the marks mean: a sheet over the buttons of the map. w, h: of the map."""
    high = HEAD + 16 + len(LEGEND) * LEGEND_ROW
    bottom = h - 2 * NAV_AWAY - NAV_BLOCK
    with p.node(tag, w - NAV_AWAY - LEGEND_W, max(bottom - high, 6), LEGEND_W, high):
        with p.node('background_frame', 0, 0, LEGEND_W, high, shape='tooltip'):
            p.rule(14, HEAD, LEGEND_W - 28)
        p.head('t_caption', 20, 0, LEGEND_W - 74, HEAD, 'pda_legend_caption', 22)
        p.tool('btn_close', LEGEND_W - 50, 9, 'cross', size=40)
        with p.node('legend_list', 6, HEAD + 8, LEGEND_W - 12, len(LEGEND) * LEGEND_ROW, scroll_profile='default',
                    always_show_scroll=0):
            for texture, size, color, words in LEGEND:
                with p.node('item', 0, 0, LEGEND_W - 12, LEGEND_ROW):
                    with p.node('image', 32 - size / 2, (LEGEND_ROW - size) / 2, size, size, stretch=1):
                        p.leaf('texture', text=texture, **color)
                    p.text('text_static', 66, 0, LEGEND_W - 84, LEGEND_ROW, words, 21)


# ---- the page of the tasks

LINE, CHOICE = 56, 48    # the followed task, the choices of the map
FILTERS = ('filter_treasures', 'filter_primary_objects', 'filter_secondary_tasks', 'filter_quest_npcs')
LIST_BUTTON = 300
LIST_W, LIST_ROW, STEP_ROW = 620, 48, 38


def tasks(p):
    left, top, w, h = page(p)
    with p.node('main_wnd', left, top, w, h):
        p.plain(0, 0, w, LINE + CHOICE, 'net')
        p.bar(0, LINE + CHOICE, w)
    under = LINE + CHOICE + BAR
    high = h - under

    p.comment('storyline_task_item: the followed task and its step, which stands after the name (gap)')
    with p.node('storyline_task_item', 0, 0, w - LINE, LINE, hint_wt=500):
        p.leaf('t_icon', 21, 7, 42, 42, stretch=1)
        p.head('t_caption', 78, 0, w - LINE - 78 - 20, LINE, size=30)
        p.text('t_step', 78, 0, 400, LINE, size=22, color='screen_dim', gap=layout.num(18 * layout.U * p.kx))
        p.leaf('t_sign', 0, LINE / 2 - 4, 8, 8, kind='box', fill='$accent')
    p.tool('btn_task_focus', w - LINE + 4, 4, 'crosshair', size=LINE - 8, hint='ui_task_btn_focus_center')

    p.button('btn_second_task', 12, LINE + 5, LIST_BUTTON - 16, 'missions_list', h=CHOICE - 10, size=22, hint='ui_show_second_task_wnd')
    each = (w - LIST_BUTTON - 24) / len(FILTERS)
    for i, tag in enumerate(FILTERS):
        p.check(tag, LIST_BUTTON + 12 + i * each, LINE + (CHOICE - layout.CHECK) / 2, each - 12, tag + '_text', size=22)

    map_window(p, 0, under, w, high)
    map_legend(p, w, high)
    task_list(p, 14, 14, LIST_W, high - 28)


def chosen_row(p):
    """The look of a row that can be chosen (CUIRow): the chosen one keeps its mark in the frame of the focus."""
    with p.node('shape', style='row'):
        p.leaf('pushed', mark='left', mark_size=2.8, mark_color='$accent', frame='$text')


def task_list(p, x, y, w, h, tag='second_task_wnd'):
    """The tasks and their steps: a sheet over the map."""
    side = w - 60       # the marks along the right edge
    with p.node(tag, x, y, w, h):
        with p.node('background_frame', 0, 0, w, h, shape='tooltip'):
            p.rule(14, HEAD, w - 28)
        p.head('t_caption', 20, 0, w - 180, HEAD, 'ui_pda_secondary_task', 24)
        p.text('t_counter', w - 146, 0, 80, HEAD, size=22, align='r', color='screen_dim')
        p.tool('btn_close', w - 50, 9, 'cross', size=40)
        with p.node('task_list', 6, HEAD + 8, w - 12, h - HEAD - 14, row_height=layout.num(LIST_ROW * layout.U),
                    gap=layout.num(2 * layout.U), bar_width=layout.num(layout.SCROLL * layout.U)):
            p.leaf('track', shape='scroll_track')
            p.leaf('thumb', shape='scroll_thumb')
        with p.node('task_item', 0, 0, w - 12 - layout.SCROLL - 6, LIST_ROW):
            chosen_row(p)
            p.leaf('activ', color='$text')
            p.leaf('unread', color='$text')
            p.leaf('read', color='$text_dim')
            p.leaf('st_story', 13, 6, 36, 36, stretch=1)
            p.head('name', 64, 0, side - 64 - 40, LIST_ROW, size=24)
            p.leaf('new', side - 24, LIST_ROW / 2 - 5, 10, 10, kind='box', fill='$accent')
            with p.node('btn_focus', side, (LIST_ROW - 28) / 2, 28, 28, hint='ui_task_btn_focus_center2'):
                p.sign('auto_static', 2, 2, 24, 'crosshair', 'text_dim')
        with p.node('step_item', 0, 0, w - 12 - layout.SCROLL - 6, STEP_ROW):
            p.leaf('sign', 68, (STEP_ROW - 18) / 2, 18, 18, kind='check', fill='$good', border=2)
            p.text('words', 98, 0, side - 98 - 12, STEP_ROW, size=21, color='screen_dim')
            p.head('words_now', 98, 0, side - 98 - 12, STEP_ROW, size=22, color='screen_ink')
            p.leaf('place', side + 2, (STEP_ROW - 24) / 2, 24, 24, stretch=1)


# ---- the sheet with the name of a mark

def mark_name(p):
    w, h = 560, 232
    with p.window('mark_name', w, h, 'st_pda_change_spot_hint', hints=False, title_tag='auto_static') as inside:
        with p.node('name', inside.x + 20, inside.y + 18, inside.w - 40, layout.FIELD, shape='field', max_symb_count=64):
            p.words(size=22)
        side = (inside.w - 52) / 2
        y = inside.bottom - layout.BUTTON - 14
        p.button('btn_accept', inside.x + 20, y, side, 'st_pda_mark_accept', style='button_primary')
        p.button('btn_cancel', inside.x + 32 + side, y, side, 'st_pda_mark_cancel')


DRAWN = {'escape': 476, 'marsh': 768, 'red_forest': 576}     # the width of the sheet of 768 lines


def drawn_map(p):
    """The maps somebody has drawn: one sheet of paper in its own proportions, nothing round it."""
    high = p.H - 64
    for level, across in DRAWN.items():
        wide = high * across / 768
        with p.node(level, (p.W - wide) / 2, 32, wide, high, stretch=1):
            p.leaf('texture', text='map_' + level)


if __name__ == '__main__':
    layout.write('pda.xml', pda, keeps=['main', 'background_static', 'noice_static', 'clock_wnd', 'clock_date_wnd', 'close_button',
                                        'hint_wnd:background', 'hint_wnd:text', 'tab:button', 'hint_strip', 'module_page'])
    layout.write('pda_disabled.xml', disabled, keeps=['frame1'])
    layout.write('pda_tasks.xml', tasks, keeps=[
        'main_wnd', 'map_wnd:main_wnd', 'map_wnd:level_frame', 'storyline_task_item:t_caption', 'btn_task_focus', 'btn_second_task',
        'btn_nav_parent:btn_nav_0', 'btn_nav_parent:btn_nav_8', *FILTERS,
        *('map_wnd:map_hint_item:' + n for n in ('simple_text', 't_icon', 't_caption', 't_time', 't_time_rem', 't_hint_text')),
        *('second_task_wnd:' + n for n in ('background_frame', 't_caption', 't_counter', 'btn_close', 'task_list', 'task_item:name')),
        *('map_legend_wnd:' + n for n in ('background_frame', 't_caption', 'btn_close', 'legend_list:item'))])
    layout.write('ui_itm_drawn_map.xml', drawn_map, keeps=list(DRAWN))
    layout.write('pda_mark_name.xml', mark_name, keeps=['mark_name:name', 'mark_name:btn_accept', 'mark_name:btn_cancel'])
