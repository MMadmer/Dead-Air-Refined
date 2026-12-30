# Writes the layouts of the talk and of the questions over the game, each for 4:3 and 16:9:
#   talk.xml            the talk (CUITalkDialogWnd): the partner's card, the history, the replies, the way to the trade
#   talk_character.xml  what the card shows (CUICharacterInfo), in the card's own coordinates
#   ui_sleep_dialog.xml the hours of a sleep (ui_sleep_dialog.script)
#   ui_dyn_msg_box.xml  a choice of one line of several, a menu at the cursor (ui_dyn_msg_box.script)
#
#   python tools\ui\talk_layout.py
import layout
from layout import AIR, BAR, POST, SCROLL, STRIP, U, num

# ---- the talk
WIDTH = 860          # the pane, with the air round it
CARD = 236           # the partner's card
FACE = 333           # his portrait
PATCH, PATCH_RIGHT = 132, 39
NAME_X = 380
SIDE = 40            # of the history, from the pane's edge
THING = 132          # what is said of a thing, behind its picture
NAME = 32            # the line of who speaks, over his words
HISTORY = POST + CARD + POST + 16  # its top
REPLY = 54           # a reply of one line
FEW, MANY = 4, 9     # so many replies always have their place; from so many on the list scrolls
DOOR = 60            # the button of the trade
FOOT = 76            # from the replies to the steel below: the button and the air round it


def talk(p):
    with p.moved(0, AIR - POST, p.W, p.H - 2 * (AIR - POST)):
        pane(p)
    lists(p, p.H - 2 * (AIR - POST))
    items(p)


def room_of_history(high):
    return high - POST - FOOT - FEW * REPLY - 10 - POST - 12 - HISTORY


def pane(p):
    x = (p.W - WIDTH) / 2
    inside, across = x + POST, WIDTH - 2 * POST
    top = p.H - POST - FOOT - FEW * REPLY
    history_h = room_of_history(p.H)

    p.comment('dar_dialog_position moves the whole to the left or the right edge of the screen, edge: so far off it')
    p.leaf('main', *p.screen)
    p.comment('voice_low, voice_air: under a voice alone the pane is as high as the replies, so far off its lower end')
    p.leaf('pane', inside, POST, across, p.H - 2 * POST, shape='talk_panel', edge=num(AIR * U * p.kx), voice_low='0', voice_air=num(14 * U))

    with p.node('left_character_icon', inside, POST, across, CARD):
        p.plain(FACE, 0, BAR, CARD, 'post')
        p.plain(FACE + BAR, 0, across - FACE - BAR, CARD, 'talk_card')
    p.leaf('rail_head', inside, POST + CARD, across, POST, shape='rail')

    p.leaf('frame_top', x + SIDE, HISTORY, WIDTH - 68, history_h)
    p.leaf('rail_replies', inside, top - 10 - POST, across, POST, shape='rail')

    p.leaf('frame_bottom', inside + POST, top, WIDTH - 56, FEW * REPLY)
    p.button('button', inside + 8, p.H - POST - 8 - DOOR, across - 16, 'ui_st_trade', h=DOOR, key_sign=1)


def lists(p, high):
    """Both lie in their frames, from the corner."""
    p.leaf('answers_list', 0, 0, WIDTH - 68, room_of_history(high), always_show_scroll=0, scroll_profile='thin',
           vert_interval=num(20 * U))
    p.comment('the replies grow upwards from min_height to max_height, then scroll; scroll_room is what the bar takes')
    p.leaf('questions_list', 0, 0, WIDTH - 56, FEW * REPLY, always_show_scroll=0, scroll_profile='thin', vert_interval=0,
           min_height=num(FEW * REPLY * U), max_height=num(MANY * REPLY * U), scroll_room=num(22 * U * p.kx))


def items(p):
    row = WIDTH - 56
    p.comment('a reply: the whole row is the button; text_keys: how far its words give way to its key')
    with p.node('question_item', 0, 0, row, REPLY, min_height=num(REPLY * U)):
        with p.node('content_text', 0, 0, row, REPLY, shape='talk_answer', text_air=num(12 * U),
                    text_right=num(20 * U * p.kx), text_keys=num(46 * U * p.kx)):
            p.words('', 23, None, valign='c', line=30, complex_mode=1, x_=num(20 * U * p.kx))
        with p.node('num_text', 14, 12, 30, 30, shape='key_chip'):
            p.words('', 20, 'text', 'c')

    line = WIDTH - 68 - 28
    p.comment('who says it, and his words under it')
    for node, color, name in (('other_answer_item', 'text', 'accent'), ('actor_answer_item', 'text_dim', 'text_muted')):
        with p.node(node, 0, 0, line, NAME + 30, min_height=num((NAME + 30) * U)):
            with p.node('name_caption', 0, 0, line, 26):
                p.words('', 22, name, stencil=True)
            with p.node('content_text', 0, NAME, line, 30):
                p.words('', 24, color, valign='t', line=34, complex_mode=1)
    # A thing says by its picture whether it was given or received.
    for node in ('iconed_answer_item', 'iconed_trade_info'):
        with p.node(node, 0, 0, line, 72, min_height=num(72 * U), only_text=1):
            p.leaf('msg_icon', 0, 4, 112, 64, stretch=1)
            with p.node('content_text', THING, 0, line - THING, 72):
                p.words('', 26, 'text', stencil=True, complex_mode=1)
    with p.node('simple_answer_item', 0, 0, line, 30, min_height=num(30 * U)):
        with p.node('content_text', 0, 0, line, 30):
            p.words('', 24, 'text', valign='t', line=34, complex_mode=1)


def character(p):
    p.comment('the portrait; the figure in its place when there is none')
    p.leaf('icon_none', (FACE - 150) / 2, (CARD - 150) / 2, 150, 150, shape='portrait_none')
    with p.node('icon', 0, 0, FACE, CARD, stretch=1):
        p.leaf('deadbody', color='$text_muted')
    p.leaf('icon_over', 0, 0, FACE, CARD, shape='portrait_frame')

    patch = WIDTH - 2 * POST - PATCH_RIGHT - PATCH
    p.leaf('commumity_icon', patch, (CARD - PATCH) / 2, PATCH, PATCH, stretch=1)
    p.comment('stacked: the name takes its own height, the lines that say something go under it, all in the middle of the card')
    with p.node('name_static', NAME_X, CARD / 2 - 82, patch - NAME_X - 50, 60, stacked=1):
        p.words('', 40, 'text', stencil=True, complex_mode=1)
    for node, top, color in (('role_static', -54, 'text_dim'), ('community_static', -14, 'text_dim'),
                             ('rank_static', 26, 'text_muted')):
        with p.node(node, NAME_X, CARD / 2 + top, patch - NAME_X - 20, 40):
            p.words('', 28, color, stencil=True)
    p.comment('x: how far behind the name; which look it has is said by the attitude')
    p.leaf('attitude_sign', 24, 0, 16, 16, shape='attitude_neutral')


# ---- the sleep
SCALE = 92           # the hours under the sky
TICKS, TICKS_TOP = 30, 12
RUNNER, RUNNER_TOP = 38, 8
SHORT = 0.28         # of a tick's height is missing on those that are no hours
ACTS = 100


def sleep(p):
    width = 1640 if p.wide else 1360
    sky_w = width - 2 * POST
    sky_h = round(sky_w * 118 / 591)
    hour = sky_w / 24
    height = POST + sky_h + SCALE + POST + ACTS + BAR + STRIP + POST
    x, y = (p.W - width) / 2, (p.H - height) / 2
    sky_x, sky_y = x + POST, y + POST
    scale_y = sky_y + sky_h + TICKS_TOP

    with p.window('background', width, height, whole=True, rails=(POST + sky_h + SCALE,), shade='world_shade'):
        p.comment('the rest is laid over it by the script, in the same coordinates')
    p.comment('the day from this minute on; the script cuts the picture at midnight')
    with p.node('sleep_static', sky_x, sky_y, sky_w, sky_h, stretch=1):
        p.leaf('texture', text='ui_inGame2_sky_panorama')
    p.comment('an hour of the scale, and the minutes left of the present one')
    pitch = hour / 6 * U
    with p.node('sleep_hour', sky_x, scale_y, hour, TICKS):
        p.leaf('shape', style='track_hours', segment=num(pitch), gap=num(pitch - 4 * U))
    with p.node('sleep_minutes', sky_x, scale_y + TICKS * SHORT, hour, TICKS * (1 - SHORT)):
        p.leaf('shape', style='track_hours', segment=num(pitch), gap=num(pitch - 4 * U), every=0)
    p.comment('what comes after the waking, under a shade, and the line of the waking')
    with p.node('static_cover', sky_x, sky_y, sky_w, sky_h + SCALE):
        p.plain(0, 0, sky_w, sky_h, 'portrait_frame')
        p.leaf('night_static', 0, 0, sky_w, sky_h + SCALE, shape='sleep_night')
    with p.node('st_marker', 0, 0, 2, sky_h):
        p.leaf('shape', fill='$text')
    for i in range(1, 25):
        with p.node('sleep_st_%d' % i, sky_x + hour * i - 40, sky_y + sky_h + 56, 80, 26):
            p.words('', 19, 'text_muted', 'c')

    p.comment('the middle of the runner stands at the hour of the waking; it is half as wide as high')
    with p.node('time_track', sky_x + hour - RUNNER / 4, sky_y + sky_h + RUNNER_TOP, hour * 23 + RUNNER / 2, RUNNER,
                shape='track_bare', is_integer=1, step=1):
        p.leaf('options_item', entry='g_sleep_time', group='sleep', depend='runtime')

    acts = sky_y + sky_h + SCALE + POST
    p.head('hours_static', x + POST + 24, acts, 400, ACTS, size=70)
    p.button('btn_sleep', x + width - POST - 18 - 420, acts + 18, 420, 'sleep_ok_button', h=64, style='button_primary',
             accel='ui_accept')
    p.comment('for a script that has a button of its own to leave by; ours has the strip below')
    p.button('btn_cancel', x + width - POST - 18 - 420 - 10 - 300, acts + 18, 300, 'Btn_Cancel', h=64)


# ---- the choice and the menu
def lines(p, w, most, row, air, size, frame, look, **words):
    """The room for `most` lines; the script makes it as high as those it has."""
    inside = w - 2 * air
    with p.node('file_item'):
        p.leaf('main', 0, 0, inside, row)
        with p.node('fn', 14, 0, inside - 28, row):
            p.words('', size, 'text_dim', **words)
        p.leaf('fd', inside - 14, 0, 14, row)
    h = most * row + 2 * air
    with p.node('form', (p.W - w) / 2 - 11, (p.H - h) / 2 - 8, w + 22, h + 22, shape='shadow'):
        p.leaf('list_frame', 11, 8, w, h, shape=frame)
        with p.node('list', 11 + air, 8 + air, inside, most * row, item_height=num(row * U), can_select=1,
                    always_show_scroll=0, scroll_profile='thin'):
            p.leaf('font', **p.font(size, words.get('stencil', False)), color='$text_dim')
            p.leaf('item', shape=look)


def choice(p):
    with p.node('multi_choice'):
        p.leaf('shade', 0, 0, p.W, p.H, shape='world_shade')
        lines(p, 760, 9, 72, POST + 14, 30, 'case', 'talk_answer', align='c', stencil=True)
    p.comment('the script puts it at the cursor')
    with p.node('context_menu'):
        lines(p, 300, 12, 38, 6, 21, 'menu', 'menu_row')


if __name__ == '__main__':
    layout.write('talk.xml', talk, keeps=[
        'main', 'pane', 'left_character_icon', 'rail_head', 'rail_replies', 'frame_top', 'frame_bottom', 'answers_list',
        'questions_list', 'button', 'question_item:content_text', 'question_item:num_text',
        'other_answer_item:content_text', 'other_answer_item:name_caption', 'actor_answer_item:content_text',
        'actor_answer_item:name_caption', 'iconed_answer_item:content_text',
        'iconed_answer_item:msg_icon', 'iconed_trade_info:content_text', 'iconed_trade_info:msg_icon',
        'simple_answer_item:content_text'])
    layout.write('talk_character.xml', character, keeps=[
        'icon', 'icon_over', 'icon_none', 'commumity_icon', 'name_static', 'community_static', 'rank_static', 'attitude_sign'])
    layout.write('ui_sleep_dialog.xml', sleep, script='ui_sleep_dialog', keeps=[
        'background:hint_strip', 'sleep_static', 'static_cover:night_static', 'st_marker', 'sleep_hour',
        'sleep_minutes', 'time_track:options_item', 'hours_static', 'btn_sleep', 'btn_cancel',
        *('sleep_st_%d' % i for i in range(1, 25))])
    layout.write('ui_dyn_msg_box.xml', choice, script='ui_dyn_msg_box', keeps=[
        kind + ':' + node for kind in ('multi_choice', 'context_menu')
        for node in ('file_item:main', 'file_item:fn', 'file_item:fd', 'form:list_frame', 'form:list')])
