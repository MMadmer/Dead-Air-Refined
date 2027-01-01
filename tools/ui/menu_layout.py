# Writes the layouts of the menus - the main one with the pause and the death (ui_mm_main.xml), its corner (ui_menu_corner.xml),
# loading and saving (ui_mm_load_dlg.xml, ui_mm_save_dlg.xml) and a new game (ui_mm_faction_select.xml) - each for 4:3 and as
# its _16 twin.
#
#   python tools\ui\menu_layout.py
#
# The nodes are those the scripts of the game ask for (ui_main_menu.script, ui_load_dialog.script, ui_save_dialog.script,
# ui_mm_faction_select.script), under their old names: a script of a mod finds each where the window has it.
import layout
from layout import AIR, BAR, CHECK, POST, U

MENU_X = 357    # the middle of the lines of the menu
LINE_W, LINE_H, STEP = 336, 56, 70
FIRST = 299     # the middle of the first line under the title


def film(p):
    """The game's own ground of the menu, for an installation without a module's screen: the middle of the frame."""
    with p.node('auto_static', 0, 0, p.W, p.H, stretch=1):
        p.raw('<texture x="%d" y="0" width="%d" height="1080">ui\\ui_static_mm_back_00</texture>' % ((1920 - p.W) // 2, p.W))


def title(p, tag):
    with p.node(tag, MENU_X - 128, 74, 256, 144, stretch=1):
        p.raw('<texture x="0" y="0" width="1502" height="845">ui\\ui_start_title</texture>')


def column(p):
    """Where the lines beside a window of the menu stand: x, width. In 16:9 those of the menu itself."""
    return (MENU_X - LINE_W / 2, LINE_W) if p.wide else (AIR, 230)


def beside(p):
    """Where a window beside those lines begins."""
    x, w = column(p)
    return x + w + (40 if p.wide else 20)


def line(p, i, tag, words, **attrs):
    """A line of a window's column, the i-th from the first of the menu."""
    x, w = column(p)
    p.button(tag, x, FIRST + i * STEP - LINE_H / 2, w, words, LINE_H, 'menu_line', 28, **attrs)


def shaded(p):
    """The ground of a window of the menu: darker, as under every one of them."""
    film(p)
    p.plain(0, 0, p.W, p.H, 'sys_shade')


# ---------------------------------------------------------------- the main menu, the pause, the death
EVERY = [('btn_options', 'ui_mm_options_n'), ('btn_credits', 'ui_mm_credits')]


def pages(wide):
    game = ('btn_master' if wide else 'btn_new_game', 'ui_mm_newgame')
    windows = ('btn_quit', 'ui_mm_quit2windows')
    main = [('btn_lastsave', 'ui_mm_continue'), game, ('btn_load', 'ui_mm_load_game'), *EVERY, windows]
    difficulty = [('btn_master', 'ui_mm_faction_sel')] if wide else [
        ('btn_novice', 'ui_mm_novice'), ('btn_stalker', 'ui_mm_stalker'), ('btn_veteran', 'ui_mm_veteran'), ('btn_master', 'ui_mm_master')]
    last = [('btn_lastsave', 'ui_mm_last_save'), ('btn_load', 'ui_mm_load_game')]
    away = [('btn_quit_to_mm', 'ui_mm_quit_game'), windows]
    # name, whether it stands in the middle of the screen, its lines
    return [
        ('menu_main', False, main),
        ('menu_network_game', False, [('btn_internet', 'ui_mp_internet'), ('btn_localnet', 'ui_mp_localnet'), ('btn_new_back', 'ui_mm_back')]),
        ('menu_main_logout', False, [game, ('btn_load', 'ui_mm_load_game'), ('btn_logout', 'ui_mm_logout'), *EVERY, windows]),
        ('menu_main_last_save', False, main),
        ('menu_new_game', False, [*difficulty, ('btn_new_back', 'ui_mm_back')]),
        ('menu_main_single', True, [('btn_ret', 'ui_mm_return_game'), *last, ('btn_save', 'ui_mm_save_game'), *EVERY, *away]),
        ('menu_main_single_dead', True, [*last, *EVERY, *away]),
        ('menu_main_mm', True, [('btn_ret', 'ui_mm_return_game'), *EVERY, ('btn_quit_to_mm', 'ui_mm_disconnect'), windows]),
    ]


def main_menu(p):
    with p.node('background', 0, 0, p.W, p.H, stretch=1):
        film(p)
    left, top = MENU_X - LINE_W / 2, FIRST - STEP / 2
    p.comment('buttons_region holds the lines, shniaga is the mark that slides to the chosen one; y_offset: its place at the first line')
    with p.node('shniaga_wnd', 0, 0, left + LINE_W + 40, p.H):
        p.leaf('buttons_region', left, top, LINE_W, p.H - top - 40, always_show_scroll=0)
        with p.node('shniaga', left, 0, LINE_W, LINE_H, shape='menu_mark'):
            with p.node('magnifire', 0, 0, LINE_W, LINE_H):
                p.raw('<y_offset>%s</y_offset>' % layout.num((top + (STEP - LINE_H) / 2) * U))
    p.raw('<button h="%s"/>' % layout.num(STEP * U))
    for name, centred, lines in pages(p.wide):
        with p.node(name, btn_height=layout.num(STEP * U), centered=1 if centred else None, **p.font(28, True), color='$accent',
                    chosen_color='$button_text', dim_color='$text_muted'):
            for line, caption in lines:
                p.leaf('btn', name=line, caption=caption)
    with p.node('menu_sound', random=0):
        p.raw('<menu_music>music\\menu</menu_music>')
    p.text('static_version', 20, 1040, 600, 28, color='text_muted')
    with p.node('msg_wnd', 0, 0, 394, 140):
        p.leaf('background', 0, 0, 394, 140, shape='tooltip')
        p.text('text', 28, 28, 340, 84, wrap=True)


def corner(p):
    """What only the menu without a game has: the title, the version, one line of news."""
    title(p, 'title')
    p.text('version', p.W - 330, 1034, 304, 26, color='text_muted', align='r')
    for tag, color in (('notice', 'text_dim'), ('alarm', 'bad')):
        p.text(tag, 350, 1010, p.W - 700, 30, size=21, color=color, align='c')


# ---------------------------------------------------------------- saves
PANE = 640                                 # the list with its scroll bar
RH, ROWS = 115, 8                          # a save, how many are seen
RW = PANE - 26
SHOT_H = RH - 8
SHOT_W = round(SHOT_H * 16 / 9)
SX = SHOT_W + 22                           # where the words of a save begin
OTHERS = [('btn_delete', 'ui_mm_delete', 'ui_action_1'), ('btn_cancel', 'ui_mm_back', 'ui_back')]


def saves(p, buttons, new):
    with p.node('background', 0, 0, p.W, p.H, stretch=1):
        shaded(p)
    px = beside(p)
    side = px + PANE + 20
    seen = p.W - AIR - side
    p.comment('title: over the menu without a game')
    title(p, 'title')
    p.comment('shot: the picture of the chosen save beside the list')
    p.leaf('shot', side, AIR, seen, seen * 9 / 16, quiet=1)
    p.comment('file_item: the sizes of a row and of its parts, for the scripts that fill it with words')
    with p.node('file_item'):
        p.leaf('main', 0, 0, RW, RH)
        p.leaf('fn', 0, 0, RW - 180, RH)
        p.leaf('fd', 0, 0, 170, RH)
    with p.node('save_row', 0, 0, RW, RH):
        with p.node('mark', 0, 0, 4, RH):
            p.leaf('shape', fill='$accent')
        p.leaf('shot', 4, 4, SHOT_W, SHOT_H)
        p.head('name', SX, 20, RW - SX - 14, 38, size=26)
        p.text('level', SX, 66, RW - SX - 200, 28, color='text_dim')
        p.text('date', RW - 14 - 190, 66, 190, 28, color='text_dim', align='r')
    with p.whole('form'):
        p.text('caption', 0, 0, 1, 1)
        p.pane(px, AIR, PANE, p.H - 2 * AIR)
        x, first = px + 6, AIR + (p.H - 2 * AIR - ROWS * RH) / 2
        if new:
            p.comment('what is written now: its picture and its name')
            p.leaf('new_shot', x + 4, first + 4, SHOT_W, SHOT_H)
            p.comment('picture: for the scripts that show the chosen save there')
            p.leaf('picture', x + 4, first + 4, SHOT_W, SHOT_H, stretch=1)
            with p.node('edit', x + SX, first + RH / 2 - 28, RW - SX - 10, 56, shape='field', file_name_mode=1, max_symb_count=48):
                p.words(size=24, x_=layout.num(16 * U * p.kx))
            first += RH
        else:
            p.comment('picture, file_caption, file_data: for the scripts that show the chosen save beside the list')
            p.leaf('picture', side, AIR, seen, seen * 9 / 16, stretch=1)
            p.text('file_caption', side, AIR + seen * 9 / 16 + 12, seen, 34, size=24, align='c')
            p.text('file_data', side, AIR + seen * 9 / 16 + 50, seen, 100, color='text_dim', align='c', wrap=True)
        p.comment('list_frame: for the scripts that have it under the list')
        p.leaf('list_frame', x, first, PANE - 10, (ROWS - new) * RH)
        with p.node('list', x, first, PANE - 10, (ROWS - new) * RH, item_height=layout.num(RH * U), can_select=1, always_show_scroll=0,
                    scroll_profile='thin'):
            p.leaf('font', **p.font(24, False), color='$text')
            p.leaf('item', shape='list_row_chosen')
        for i, (tag, words, accel) in enumerate(buttons):
            line(p, i, tag, words, accel=accel)


def load(p):
    saves(p, [('btn_load', 'ui_mm_load', 'ui_accept'), *OTHERS], False)


def save(p):
    saves(p, [('btn_save', 'ui_mm_save', 'gpSTART'), *OTHERS], True)


# ---------------------------------------------------------------- a new game
SIGNS = ['pack', 'pistol', 'medkit', 'gem', 'wrench', 'shield', 'helmet', 'knife', 'gear', 'cutlery', 'trefoil', 'crosshair', 'paw',
         'star', 'binocular', 'bolt']      # of the sets, by their numbers
MODES = [('hardcore', 'st_cap_check_hardcore'), ('survival', 'st_cap_check_survival'), ('laststand_mode', 'st_cap_check_lasstand_mode')]
OPTIONS = [(n, 'st_cap_check_' + n) for n in ('easy_mode', 'good_wpn', 'good_loot')]
NAME, HEAD, SET = 62, 44, 44               # the row of the name, of a sum, of a set
LOW = 3 * SET + 14                         # the modes and the options
TELL = 158                                 # what the chosen set is
FORM_H = 1000


def loadouts(p, x, y, w, high, band):
    """The two lists and what the chosen set is. band: whether the band of the modules follows."""
    half = (w - POST) / 2
    # The steel lies in the frame of the first list and in that of the words: they change places with the lists.
    with p.node('loadout1'):
        with p.node('frame', x, y, w, high + BAR):
            p.post(half, -2, high + 4)
            for at in (0, half + POST):
                p.rule(at + 8, HEAD, half - 16)
            p.bar(0, high, w)
        listing(p, x, y, half, high, 'st_loadout1_caption')
    with p.node('loadout2'):
        p.leaf('frame', x + half + POST, y, half, high)
        listing(p, x + half + POST, y, half, high, 'st_loadout2_caption')
    y += high + BAR
    with p.node('loadout_description'):
        with p.node('list_frame', x, y, w, TELL + (BAR if band else 0)):
            if band:
                p.bar(0, TELL, w)
        p.leaf('sign', x + 26, y + TELL / 2 - 34, 68, 68)
        p.head('name', x + 122, y + 10, w - 440, 40, size=26)
        p.text('points', x + w - 340, y + 14, 300, 32, color='text_dim', align='r')
        p.leaf('scroll_v', x + 122, y + 58, w - 122 - 8, TELL - 66, right_ident=0, left_ident=0, top_indent=0, bottom_indent=0, vert_interval=0,
               always_show_scroll=0, scroll_profile='thin')
        p.text('desc_win', 0, 0, w - 122 - 40, 29, size=21, wrap=True, line=29)


def listing(p, x, y, w, high, caption):
    p.text('caption', x + 18, y, w - 140, HEAD, caption, 21, 'text_dim')
    p.comment('sum stands after the words of the caption')
    p.head('sum', x + 30, y, 100, HEAD, size=26)
    with p.node('list', x + 4, y + HEAD + 6, w - 8, (high - HEAD - 10) // SET * SET, item_height=layout.num(SET * U), can_select=1,
                always_show_scroll=0, scroll_profile='thin'):
        p.leaf('font', **p.font(21, False), color='$text_dim')
        p.leaf('item', shape='list_row_chosen')


def choices(p, x, y, w, rows):
    for i, (name, words) in enumerate(rows):
        at = y + 7 + i * SET + (SET - CHECK) / 2
        p.check('check_' + name, x + 22, at, w - 44, words, 21)
        p.comment('its words are its own')
        p.text('cap_check_' + name, x + 22, at, 1, 1)


def new_game(p):
    w = 1240 if p.wide else 880
    fx, fy = p.W - w - (AIR if p.wide else 20), 40
    x, y, iw = fx + POST, fy + POST, w - 2 * POST
    half = (iw - POST) / 2
    band = 60 if p.wide else 104
    with p.node('background', 0, 0, p.W, p.H, stretch=1):
        shaded(p)
        title(p, 'auto_static')
    with p.node('main_dialog'):
        with p.node('dialog', 0, 0, p.W, p.H):
            p.pane(x, y, iw, FORM_H - 2 * POST)
            p.plain(x, y, iw, NAME, 'net')
            p.bar(x, y + NAME, iw)
        p.text('cap_character_name', x + 22, y, 70, NAME, 'st_mm_faction_cap_character_name', 24, 'text_dim')
        field = (x + 92, y + 8, 560 if p.wide else 290, 46)
        with p.node('input_character_name', *field, shape='field', max_symb_count=48):
            p.words(size=24, x_=layout.num(16 * U * p.kx))
        p.comment('how fast the Zone decays (dead_air_x64_life_zone.script)')
        speed = 284 if p.wide else 262
        p.text('cap_zone_speed', x + iw - 22 - speed - 12 - 190, y, 190, NAME, 'ui_mm_zone_speed', 21, 'text_dim', 'r')
        with p.node('list_zone_speed', x + iw - 22 - speed, y + 10, speed, 42, list_length=6):
            p.leaf('list_font', **p.font(21, False), color='$text')
        p.comment('over the field while there is no name in it')
        with p.node('name_refused', *field):
            p.leaf('shape', kind='box', fill='#00000000', line='$bad', border=2)

        top, bottom = y + NAME + BAR, fy + FORM_H - POST - LOW
        high = bottom - BAR - TELL - BAR - top
        loadouts(p, x, top, iw, high - band - BAR, True)
        p.comment('the same without the band of the modules')
        with p.node('without_band'):
            loadouts(p, x, top, iw, high, False)

        p.comment('module_band: the mode a module gives and the rules of the world left to the player (dead_air_x64_mode_select.script)')
        with p.node('module_band', x, bottom - BAR - band, iw, band):
            p.text('cap_mode', 22, 0, 130, 60, 'st_dax64_module_mode', 21, 'text_dim')
            with p.node('list_mode', 156, 9, 290, 42, list_length=6):
                p.leaf('list_font', **p.font(21, False), color='$text')
            at, row = (462, 0) if p.wide else (22, 48)
            for i in range(3):
                p.check('check_world_%d' % (i + 1), at + i * (iw - at) / 3, row + (60 - CHECK) / 2, (iw - at) / 3 - 10, '', 20)

        with p.node('frame_buttons', x, bottom - BAR, iw, LOW + BAR):
            p.bar(0, 0, iw)
            p.post(half, BAR - 2, LOW + 4)
        p.comment('modes, options: the columns; choice: a row of them')
        for tag, at in (('modes', 0), ('options', half + POST)):
            p.leaf(tag, x + at + 8, bottom + 7, half - 12, 3 * SET, right_ident=0, left_ident=0, top_indent=0, bottom_indent=0, vert_interval=0,
                   always_show_scroll=0, scroll_profile='thin')
        with p.node('choice', 0, 0, half - 26, SET):
            p.leaf('check', 14, (SET - CHECK) / 2, half - 26 - 28, CHECK)
        choices(p, x, bottom, half, MODES)
        choices(p, x + half + POST, bottom, half, OPTIONS)

        p.comment('a set in a list: what is dear stands there while there are not points enough')
        rw = half - 8 - 14
        with p.node('loadout_set', 0, 0, rw, SET):
            p.leaf('sign', 14, SET / 2 - 13, 26, 26)
            p.leaf('name', 54, 0, rw - 54 - 90, SET)
            p.head('price', rw - 90, 0, 76, SET, size=24, color='text_dim', align='r')
            p.text('name_dear', 54, 0, rw - 54 - 90, SET, size=21, color='text_muted')
            p.head('price_dear', rw - 90, 0, 76, SET, size=24, color='bad', align='r')
        with p.node('set_signs'):
            for i, kind in enumerate(SIGNS):
                p.sign('sign_%d' % (i + 1), 0, 0, 26, kind, 'text_dim')

        p.comment('list_starts: where the game begins, for the developer')
        with p.node('list_starts', MENU_X - LINE_W / 2, FIRST + 2 * STEP, LINE_W, 42):
            p.leaf('list_font', **p.font(21, False), color='$text')
        for i, (tag, words, accel) in enumerate((('btn_submit', 'st_mm_faction_submit', 'gpSTART'), ('btn_back', 'ui_mm_cancel', 'ui_back'))):
            p.button(tag, MENU_X - LINE_W / 2, FIRST + i * STEP - LINE_H / 2, LINE_W, words, LINE_H, 'menu_line', 28, accel=accel)
    p.comment('hint_wnd: what a mode or an option means, at the edge of the window beside its row')
    with p.node('hint_wnd', fx - 340, 0, 330, 100):
        p.leaf('background', 0, 0, 330, 100, shape='tooltip')
        p.text('text', 18, 17, 294, 66, wrap=True, line=27)


def under(path, *names):
    return [path + ':' + n for n in names]


KEEPS_SAVES = ['background', *under('file_item', 'main', 'fn', 'fd'), *under('form', 'caption', 'list_frame', 'list', 'btn_delete', 'btn_cancel')]
LISTS = [*under('loadout1', 'frame', 'caption', 'list'), *under('loadout2', 'frame', 'caption', 'list'),
         *under('loadout_description', 'list_frame', 'scroll_v', 'desc_win')]
KEEPS_GAME = ['background', *under('main_dialog', 'dialog', 'btn_back', 'btn_submit', 'cap_character_name', 'input_character_name', 'list_starts',
                                   'frame_buttons', *LISTS, *under('without_band', *LISTS)),
              *under('main_dialog', *(part + n for n, _ in MODES + OPTIONS for part in ('check_', 'cap_check_'))),
              *under('hint_wnd', 'background', 'text')]

if __name__ == '__main__':
    layout.write('ui_mm_main.xml', main_menu, [
        'background', 'shniaga_wnd:buttons_region', 'shniaga_wnd:shniaga:magnifire:y_offset', 'button', 'menu_main:btn', 'menu_network_game:btn',
        'menu_main_logout:btn', 'menu_main_last_save:btn', 'menu_new_game:btn', 'menu_main_single:btn', 'menu_main_single_dead:btn',
        'menu_main_mm:btn', 'menu_sound:menu_music', 'static_version', 'msg_wnd:background', 'msg_wnd:text'])
    layout.write('ui_menu_corner.xml', corner, ['title', 'version', 'notice', 'alarm'])
    layout.write('ui_mm_load_dlg.xml', load, [*KEEPS_SAVES, *under('form', 'picture', 'file_caption', 'file_data', 'btn_load')], script='ui_load_dialog')
    layout.write('ui_mm_save_dlg.xml', save, [*KEEPS_SAVES, *under('form', 'edit', 'new_shot', 'picture', 'btn_save')], script='ui_save_dialog')
    layout.write('ui_mm_faction_select.xml', new_game, KEEPS_GAME, script='ui_mm_faction_select')
