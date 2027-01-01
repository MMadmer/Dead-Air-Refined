# Writes the layouts of the game's own windows that stand over the menus: the mods (ui_mods.xml), the update
# (ui_update.xml), a major release (ui_update_major.xml), the download of the files of the mod (ui_content.xml), the report
# of an error (ui_bug_report.xml), the first choices of a new player (ui_first_choices.xml), the questions over them (message_box_sys_*.xml) and the sign of a saving
# (ui_save_indicator.xml).
import os

import layout
from layout import BAR, CHECK, FIELD, HEAD, POST, SCROLL, STRIP, TOOL, U, num

NET = 62           # the sheet behind the head of the window of the mods
SIDE = POST + 22   # from the edge of a question to its text
GAP = 10           # between buttons in a row
BIG = 48           # their height


def across(p, v):
    return num(v * U * p.kx)


def down(v):
    return num(v * U)


def picture(p, x, y, w, h, texture):
    """A view of the game behind the scan lines of its little screen."""
    with p.node('auto_static', x, y, w, h, stretch=1):
        p.leaf('texture', text=texture)
    p.plain(x, y, w, h, 'portrait_frame')


def scale(p, tag, x, y, w, h, **attrs):
    with p.node(tag, x, y, w, h, horz=1, min=0, max=100, pos=0, **attrs):
        p.leaf('progress', shape='sys_bar_tall' if h >= 24 else 'sys_bar_fill')
        p.leaf('background', shape='sys_bar_track')


def scroll(p, tag, x, y, w, h, gap=0, **attrs):
    p.leaf(tag, x, y, w, h, always_show_scroll=0, scroll_profile='thin', vert_interval=down(gap), **attrs)


def field(p, tag, x, y, w, h, most, lines=False, frame=True, **attrs):
    with p.node(tag, x, y, w, h, max_symb_count=most, multiline=1 if lines else None, **attrs):
        if frame:
            p.leaf('shape', style='field')
        if lines:
            p.leaf('text', text='', x_=across(p, 14), y_=down(9), **p.font(20, False), align='l', vert_align='t', complex_mode=1,
                   color='$text')
        else:
            p.leaf('text', text='', x_=across(p, 14 if frame else 2), y_=0, **p.font(20, False), align='l', vert_align='c', color='$text')


def said(p, tag, x, y, w, h, kind, colour, size=21, words='', edge=False):
    """A line with a sign before it: what went wrong, what to look out for. The words wrap in their own node, the sign stands
    to the left of it. edge: thin steel under the line."""
    back = size + 22
    room = h - (BAR if edge else 0)
    with p.node(tag, x + back, y, w - back, h):
        p.sign('auto_static', -back, (room - size - 3) / 2, size + 3, kind, colour)
        if edge:
            p.bar(-back - 24, room, w + 48)
        p.leaf('text', text=words, **p.font(size, False), align='l', vert_align='c', y_=down(-BAR / 2) if edge else None,
               complex_mode=1, color='$' + ('text' if colour in ('negative', 'warn') else colour))


def middle(p, tag, x, y, w, h, size, colour='text', words=''):
    """Words that wrap, in the middle of their place."""
    with p.node(tag, x, y, w, h):
        p.leaf('text', text=words, **p.font(size, False), align='c', vert_align='c', complex_mode=1, color='$' + colour)


def changes(p, x, y, w, h):
    """The list of what is new: the scroll, the look of its words, the mark before each."""
    scroll(p, 'changes', x, y, w, h, 16)
    p.text('changes_text', 22, 0, w - 22 - SCROLL, 20, '', 20, wrap=True)
    # Two ticks: they stand upright in a place that is wider than high.
    with p.node('changes_mark', 0, 3, 16, 14):
        p.leaf('shape', kind='ticks', fill='$accent_dim', segment=down(5), gap=down(2), fraction=.6)


# ---- the update and a major release
def release(p, h, texture, warning):
    w, sw = 1180, 372
    with p.window('main', w, h, 'st_update_major_caption' if warning else '', posts=[POST + sw], hints=False, shade='sys_shade'):
        top, deep = POST + HEAD + BAR, h - 2 * POST - HEAD - BAR
        p.tool('cancel' if warning else 'close', w - POST - 52, POST + (HEAD - TOOL) / 2, 'cross')
        # what it is, at the left
        foot = top + deep - 60
        seen = deep - 60 - 104 - 24 - (0 if warning else 46)
        picture(p, POST, top, sw, seen, texture)
        p.text('installed', POST + 24, top + seen + 10, sw - 48, 28, '', 22, 'text_muted')
        p.text('version', POST + 22, top + seen + 34, sw - 44, 76, '', 70, stencil=True)
        if not warning:
            p.text('size', POST + 22, top + seen + 70, sw - 44, 34, '', 26, 'text_dim', align='r', stencil=True)
            scale(p, 'progress', POST + 12, foot - 38, sw - 24, 24)
        p.button('action', POST + 12, foot, sw - 24, 'st_update_major_open' if warning else 'st_update_download', BIG,
                 'button_primary')
        if not warning:
            p.button('cancel', POST + 12, foot, sw - 24, 'st_mods_cancel', BIG)
        # what it brings, at the right
        x, wide = 2 * POST + sw + 24, w - 3 * POST - sw - 48
        line = 78 + BAR
        said(p, 'warning' if warning else 'error', x, top, wide, line, 'warning' if warning else 'cross', 'warn' if warning else 'negative',
             22, edge=True)
        at = top + (line if warning else 0)
        end = top + deep - (62 if warning else 14)
        p.head('theme', x, at + 14, wide, 36, '', 26, wrap=True)
        changes(p, x, at + 60, wide + 14, end - at - 60)
        if warning:
            p.check('disable_checks', x, top + deep - 46, wide, 'st_update_major_disable')


def update(p):
    release(p, 748, 'ui\\ui_sys_update', False)


def major(p):
    release(p, 500, 'ui\\ui_sys_update_major', True)


# ---- the files of the mod
def content(p):
    w, view = 860, 400
    x, wide = SIDE, w - 2 * SIDE
    top = POST + HEAD + BAR + 22
    line = top + view + 16
    comb = line + 44
    foot = comb + 58
    with p.window('main', w, foot + BIG + 20 + POST, 'st_content_caption', hints=False, shade='sys_shade'):
        with p.node('picture', x, top, wide, view + 16):
            picture(p, 0, 0, wide, view, 'ui\\ui_sys_content')
        p.text('size', x, line, wide, 28, '', 21)
        said(p, 'error', x, line, wide, 28, 'cross', 'negative', 20)
        scale(p, 'progress', x, comb, wide, 34)
        half = (wide + 4 - GAP) / 2
        p.button('action', x - 2, foot, half, 'st_content_repair', BIG, 'button_primary')
        p.button('exit', x - 2 + half + GAP, foot, half, 'st_content_exit', BIG)


# ---- the report of an error
def report(p):
    w = 860
    x, wide = SIDE, w - 2 * SIDE
    y = POST + HEAD + BAR + 18
    with p.window('main', w, y + 542, 'st_bug_report_caption', hints=False, shade='sys_shade'):
        p.text('title_label', x, y, wide, 28, 'st_services_report_title', 19, 'text_dim')
        field(p, 'title', x, y + 30, wide, FIELD, 200)
        scale(p, 'title_scale', x, y + 77, wide, 8)
        p.text('description_label', x, y + 92, wide, 28, 'st_services_report_text', 19, 'text_dim')
        field(p, 'description', x, y + 122, wide, 260, 10000, lines=True)
        scale(p, 'description_scale', x, y + 387, wide, 8)
        at = y + 408
        with p.node('attach_dump', x, at, CHECK, CHECK):
            p.leaf('shape', style='check')
        p.text('attach_label', x + 42, at, wide - 90, CHECK, 'st_bug_report_attach_dump', 20)
        said(p, 'status', x, at - 11, wide - 44, 50, 'cross', 'negative', 20)
        p.sign('server_sign', x + wide - 30, at, 28, 'globe', 'text_muted')
        scale(p, 'progress', x, at, wide, 28)
        half = (wide + 4 - GAP) / 2
        p.button('submit', x - 2, at + 52, half, 'st_bug_report_submit', BIG, 'button_primary')
        p.button('cancel', x - 2 + half + GAP, at + 52, half, 'ui_mm_cancel', BIG)


# ---- a question of the game over these windows
FIRST_CHOICES = (('g_gore', 'ui_mm_da_gore', 'ui_mm_gore_hint'),
                 ('snd_streamer_mode', 'ui_mm_da_streamer_mode', 'st_da_x64_sound_hint_streamer_mode'))


def first_choices(p):
    """What is asked before the first game, a row for each: a check, its name and what it does; then the colours of the picture."""
    each, w = 118, 860
    h = 2 * POST + HEAD + BAR + 18 + each * (len(FIRST_CHOICES) + 1) + BAR + 16 + BIG + 16
    with p.window('main', w, h, 'st_first_choices', hints=False) as inside:
        for i, (variable, words, about) in enumerate(FIRST_CHOICES):
            x, y = inside.x + 26, inside.y + 18 + i * each
            with p.node('choice_%d' % i, x, y, inside.w - 52, CHECK):
                p.leaf('options_item', entry=variable, group='first_choices')
                p.leaf('shape', style='check')
                p.leaf('text', text=words, **p.font(26, True), align='l', vert_align='c', color='$text')
            p.text('auto_static', x + CHECK + 14, y + CHECK + 8, inside.w - 52 - CHECK - 14, 60, about, 20, 'text_dim', wrap=True)
        x, y, wide = inside.x + 26 + CHECK + 14, inside.y + 18 + len(FIRST_CHOICES) * each, 300
        p.text('auto_static', x, y, inside.right - 26 - wide - x, FIELD, 'ui_mm_da_color_preset', 26, stencil=True)
        with p.node('colors', inside.right - 26 - wide, y, wide, FIELD, list_length=8):
            p.leaf('list_font', **p.font(21, False), color='$text')
        p.text('auto_static', x, y + FIELD + 8, inside.right - 26 - x, 60, 'st_first_choices_colors', 20, 'text_dim', wrap=True)
        foot = inside.bottom - BIG - 16
        p.bar(inside.x, foot - 16 - BAR, inside.w)
        p.text('auto_static', inside.x + 26, foot, inside.w - 52 - 280, BIG, 'st_first_choices_later', 20, 'text_muted')
        p.button('done', inside.right - 26 - 260, foot, 260, 'st_first_choices_done', BIG, 'button_primary')


def message(p, kind):
    w, h = 700, 236
    ask = kind == 'yes_no'
    with p.node('message_box_sys_' + kind, (p.W - w) / 2, (p.H - h) / 2, w, h, type=kind, shape='case_box', grows=1):
        middle(p, 'message_text', SIDE, POST + 12, w - 2 * SIDE, h - 2 * POST - BIG - 44, 22, words='a')
        y = h - POST - 20 - BIG
        half = (w - 2 * POST - 40 - GAP) / 2
        rows = [('button_yes', 'Btn_Yes', POST + 20, half, 'button_primary'), ('button_no', 'Btn_No', POST + 20 + half + GAP, half, 'button')]
        for tag, words, x, wide, style in rows if ask else [('button_ok', 'Btn_OK', (w - half) / 2, half, 'button_primary')]:
            with p.node(tag, x, y, wide, BIG, check_mode=0):
                p.leaf('window_name', text=tag)
                p.leaf('shape', style=style)
                p.leaf('text', text=words, **p.font(24, True), align='c', vert_align='c')


# ---- the mods
def chip(p, tag, x, y, w, words='', kind=None, h=32, look='tool_button', name=None, at=9, size=18, **attrs):
    """A small slab: a link, a filter. kind: the sign before the words."""
    with p.node(tag, x, y, w, h, **attrs):
        p.leaf('shape', style=look)
        if words is not None:
            p.leaf('text', text=words, x_=across(p, 34) if kind else None, **p.font(20, False), align='l' if kind else 'c', vert_align='c')
        if kind:
            p.sign(name or 'auto_static', at, (h - size) / 2, size, kind, 'text_dim')


def star(p, x, y, size, gap, colour):
    with p.node('star', x, y, size, size, step=across(p, size + gap)):
        p.leaf('shape', kind='star', fill='$' + colour, line='$tick_off')


def card(p, w, h, gap):
    """One mod of the grid: its place is counted by the window, the rest lies in it."""
    cap = 82
    ph = h - cap
    with p.node('row', 0, 0, w, h, gap=down(gap)):
        p.leaf('thumb_frame', 0, 0, w, ph, shape='slot')
        p.leaf('thumb', 0, 0, w, ph, stretch=1)
        p.head('initial', 0, 0, w, ph, '', 70, color='text_dim', align='c')
        p.leaf('scan', 0, 0, w, ph, shape='portrait_frame')
        with p.node('off', 0, 0, w, ph):
            p.leaf('shape', kind='box', fill='#0000009E')
        p.plain(0, ph, w, cap, 'slot')
        p.text('name', 10, ph + 5, w - 18, 26, '', 21)
        p.text('meta', 10, ph + 30, w - 56, 24, '', 18, 'text_muted')
        p.text('tags', 10, ph + 54, w - 20, 24, '', 17, 'text_dim')
        with p.node('star', w - 58, ph + 34, 15, 15):
            p.leaf('shape', kind='star', fill='$text_dim')
        p.text('rating', w - 44, ph + 29, 34, 26, '', 19, 'text_dim', align='r')
        p.sign('sign', w - 40, 10, 30, 'shield', 'good')
        scale(p, 'progress', 10, ph + 36, w - 20, 12)
        p.check('check', w - 38, ph + 27, CHECK)
        with p.node('chosen', 0, 0, w, h):
            p.leaf('shape', kind='box', fill='#00000000', line='$accent', border=1.4)
        with p.node('low', 0, h - 4, w, 4):
            p.leaf('shape', kind='box', fill='$accent')
        p.leaf('focus', -6, -6, w + 12, h + 12, shape='focus')


def page(p, x, y, w, h):
    """The page of the chosen mod: the window lays its lines one under another, here are their looks and their left edges."""
    side, pic = 24, 300
    with p.node('details', x, y, w, h, gap=down(4), block=down(14)):
        p.leaf('thumb_frame', 0, 0, pic, pic, shape='slot')
        p.leaf('thumb', 0, 0, pic, pic, stretch=1)
        p.head('initial', 0, 0, pic, pic, '', 70, color='text_dim', align='c')
        p.leaf('scan', 0, 0, pic, pic, shape='portrait_frame')
        tx = pic + side
        tw = w - tx - 20
        p.head('name', tx, 12, tw, 44, '', 30, wrap=True)
        p.text('author', tx, 0, tw, 26, '', 20, 'text_dim')
        p.text('tags', tx, 0, tw, 26, '', 19, wrap=True)
        p.text('version', tx, 0, tw, 26, '', 20)
        p.sign('news_sign', tx, 0, 18, 'upgrade', 'accent')
        p.text('news', tx, 0, 160, 26, '', 20, 'accent')
        p.text('status', tx, 0, tw, 26, '', 20, wrap=True)
        p.text('vt', tx, 0, tw, 26, '', 18, wrap=True)
        p.text('mode', tx, 0, tw, 26, '', 19, 'text_dim', wrap=True)
        with p.node('network', tx, 0, tw, 26):
            p.sign('auto_static', 0, 2, 22, 'globe', 'warn')
            p.leaf('text', text='st_mods_network', x_=across(p, 32), **p.font(20, False), align='l', vert_align='c', color='$warn')
        star(p, tx, 0, 22, 4, 'text')
        p.text('rating', tx + 140, 0, 60, 28, '', 22)
        p.text('votes', tx, 0, tw, 26, '', 18, 'text_muted', align='r')
        # the row of buttons shares its width among those that are there
        third = (w - 2 * side - 2 * GAP) / 3
        p.button('primary', side, 0, third, '', BIG, 'button_primary')
        p.button('toggle', side + third + GAP, 0, third, '', BIG)
        p.button('remove', side + 2 * (third + GAP), 0, third, 'st_mods_remove', BIG)
        scale(p, 'progress', side, 0, w - 2 * side - TOOL - GAP, 26)
        p.tool('stop', w - side - TOOL, 0, 'cross', hint='st_mods_cancel')
        chip(p, 'vt_report', side, 0, 132, 'st_services_virustotal', 'shield', name='shield', hint='st_mods_vt_report')
        chip(p, 'vt_check', side, 0, 34, None, 'again', size=16, hint='st_mods_vt_check')
        chip(p, 'link', side, 0, 80, '', gap=down(6), padding=across(p, 12))
        p.leaf('body_rule', 0, 0, w, BAR, shape='bar')
        inner = w - side - 14
        scroll(p, 'body', side, 0, inner, 100, 14, top_indent=down(14), bottom_indent=down(14))
        p.text('body_text', 0, 0, inner - SCROLL, 28, '', 20, wrap=True)
        p.text('body_note', 0, 0, inner - SCROLL, 26, '', 19, 'text_muted', wrap=True)
        with p.node('reviews_head', 0, 0, inner - SCROLL, 40):
            p.text('title', 0, 0, 240, 40, 'st_mods_reviews', 22)
            p.button('write', -230, 1, 226, 'st_mods_write_review', 38)
        with p.node('review', 0, 0, inner - SCROLL, 60):
            star(p, 0, 5, 15, 3, 'text')
            p.text('head', 100, 0, inner - 110, 24, '', 18, 'text_muted')
            p.text('text', 0, 26, inner - SCROLL, 26, '', 19, 'text_dim', wrap=True)


def question(p):
    """The box of every question of the window: a part a question has no use for folds away."""
    w, side = 700, 190
    x, wide = SIDE, w - 2 * SIDE
    top = POST + HEAD + BAR + 22
    text = top + side + 16
    entry = text + 76 + 16
    foot = entry + FIELD + 19 + 38
    h = foot + BIG + 20 + POST
    with p.window('prompt', w, h, '', hints=False, shade='sys_shade'):
        step = side + GAP
        p.leaf('picture', x, top, side, side, stretch=1, step=across(p, step), most=2)
        p.head('picture_initial', x, top, side, side, '', 70, color='text_dim', align='c')
        p.leaf('picture_scan', x, top, side, side, shape='portrait_frame')
        p.sign('picture_sign', x + side - 46, top + 10, 36, 'shield', 'good')
        lx = x + side + 22
        lw = w - SIDE - lx
        p.text('note', lx, top + 4, lw, 28, '', 22, gap=down(12), wrap=True)
        p.head('size', lx, top + 4, lw, 38, '', 30)
        for tag, kind in (('network', 'globe'), ('doubt', 'shield')):
            with p.node(tag, lx + 36, top + 4, lw - 36, 30):
                p.sign('auto_static', -36, 0, 24, kind, 'warn')
                p.leaf('text', text='st_mods_network' if tag == 'network' else '', **p.font(20, False), align='l', vert_align='t',
                       complex_mode=1, color='$warn')
        p.text('text', x, text, wide, 76, '', 20, 'text_dim', wrap=True)
        field(p, 'input', x, entry, wide, FIELD, 128, password=1)
        scale(p, 'input_scale', x, entry + FIELD + 8, wide, 8)
        p.text('error', x, entry + FIELD + 20, wide, 26, '', 18, 'bad')
        half = (wide + 4 - GAP) / 2
        p.button('accept', x - 2, foot, half, '', BIG, 'button_primary')
        p.button('cancel', x - 2 + half + GAP, foot, half, 'st_mods_cancel', BIG)


def review(p):
    w = 700
    x, wide = SIDE, w - 2 * SIDE
    y = POST + HEAD + BAR + 20
    with p.window('review', w, y + 414, '', hints=False, shade='sys_shade'):
        size, gap = 52, 18
        left = x + (wide - 5 * size - 4 * gap) / 2
        with p.node('star', left, y, size, size, step=across(p, size + gap)):
            p.leaf('normal', kind='star', fill='$tick_off', line='$tick_off')
            p.leaf('highlight', kind='star', fill='$accent', line='$accent', frame='$text', frame_out=down(8))
            p.leaf('pushed', kind='star', fill='$accent', line='$accent')
            p.leaf('checked', kind='star', fill='$accent', line='$accent')
            p.leaf('disabled', kind='star', fill='$tick_off', line='$tick_off')
        p.text('name_label', x, y + 62, wide, 28, 'st_services_name', 19, 'text_dim')
        field(p, 'name', x, y + 92, wide, FIELD, 32)
        field(p, 'text', x, y + 150, wide, 150, 2000, lines=True)
        scale(p, 'scale', x, y + 306, wide, 8)
        said(p, 'status', x, y + 302, wide, 24, 'cross', 'negative', 18)
        half = (wide + 4 - GAP) / 2
        p.button('send', x - 2, y + 332, half, 'st_mods_review_send', BIG, 'button_primary')
        p.button('cancel', x - 2 + half + GAP, y + 332, half, 'st_mods_cancel', BIG)


def mods(p):
    """Over the menu, in the middle of it: the air at the sides is the menu's."""
    with p.aired(160 if p.wide else 54):
        shelf(p)


def shelf(p):
    list_w = 934 if p.wide else 694
    page_x = 2 * POST + list_w
    page_w = p.W - POST - page_x
    top = POST + NET + POST
    with p.whole('main'):
        p.plain(*p.screen, 'sys_shade')
        foot = p.H - POST - STRIP - BAR
        p.pane(POST, POST, p.W - 2 * POST, foot - POST)
        p.leaf('hint_strip', POST, foot + BAR, p.W - 2 * POST, STRIP)
        deep = foot - top
        p.plain(POST, POST, p.W - 2 * POST, NET, 'net')
        p.rail(POST, POST + NET, p.W - 2 * POST)
        # the head: the two lists, the modes, the way out
        x, tab = POST + 46, 220
        for tag, words in (('tab_installed', 'st_mods_tab_installed'), ('tab_browser', 'st_mods_tab_browser')):
            p.button(tag, x, POST + 7, tab, words, BIG, 'tab', 22)
            x += tab + 2
        if p.wide:
            p.button('update_all', POST + list_w - 252, POST + 10, 240, 'st_mods_update_all', TOOL)
        else:
            p.tool('update_all', POST + list_w - TOOL - 8, POST + 10, 'upgrade', hint='st_mods_update_all')
        p.check('protect', page_x + 22, POST + 17, 250, 'st_mods_protect_caption')
        p.check('versions', page_x + 292, POST + 17, 270, 'st_services_any_version')
        p.tool('back', p.W - POST - 52, POST + 10, 'cross')
        # the search, the order and the tags over the pictures
        with p.node('toolbar', POST, top, list_w, 66):
            wide, y = list_w - 534 if p.wide else list_w - 448, 12
            sort_w, tags_w = (270, 220) if p.wide else (244, 160)
            p.leaf('search_back', 12, y, wide, FIELD, shape='field')
            p.sign('search_icon', 24, y + 11, 20, 'search', 'text_dim')
            p.text('search_hint', 58, y, wide - 60, FIELD, 'st_services_search', 20, 'text_muted')
            field(p, 'search', 56, y, wide - 116, FIELD, 64, frame=False)
            with p.node('search_clear', 12 + wide - 34, y + 9, 24, 24):
                p.leaf('normal', kind='cross', fill='$text_dim', border=1.5)
                p.leaf('highlight', kind='cross', fill='$text', border=1.5, frame='$text', frame_out=down(3))
                p.leaf('pushed', kind='cross', fill='$accent', border=1.5)
            with p.node('stored', 12 + wide - 64, y + 10, 22, 22, hint='st_services_no_net'):
                p.leaf('shape', kind='globe', fill='$bad')
            with p.node('sort', list_w - 12 - tags_w - 10 - sort_w, y, sort_w, FIELD, list_length=5):
                p.leaf('list_font', **p.font(20, False), color='$text')
            with p.node('tags_button', list_w - 12 - tags_w, y, tags_w, FIELD):
                p.leaf('shape', style='field')
                p.leaf('text', text='st_services_tags', x_=across(p, 14), **p.font(20, False), align='l', vert_align='c')
                p.plain(tags_w - 32, 13, 16, 16, 'arrow_down')
        # the grid
        gap, side = 12, 14
        columns = max(2, round(list_w / 232))
        w = (list_w - 44 - gap * (columns - 1)) / columns
        h = (deep - 68 - 14 - 2 * gap) / 3
        inner = columns * (w + gap) - gap
        p.leaf('list', POST + side - 6, top + 62, list_w - side + 2, deep - 62 - 6, always_show_scroll=0, scroll_profile='thin',
               left_ident=across(p, 6), top_indent=down(6), bottom_indent=down(6),
               right_ident=across(p, list_w - side + 2 - 6 - SCROLL - inner - 2))
        middle(p, 'list_status', POST + 80, top + 70, list_w - 160, deep - 140, 22, 'text_dim')
        card(p, w, h, gap)
        page(p, page_x, top, page_w, deep)
        with p.node('pane', page_x - POST, top - POST, POST, deep + POST):
            p.post(0, 0, deep + POST)
        # in place of both panes: no catalog yet, or none at all
        with p.node('catalog', POST, top, p.W - 2 * POST, deep):
            m = (p.W - 2 * POST) / 2
            p.sign('globe', m - 110, 180, 220, 'globe', 'text_muted')
            p.sign('cross', m + 48, 338, 72, 'cross', 'negative')
            p.head('text', 0, 446, p.W - 2 * POST, 50, 'st_services_no_net', 40, align='c')
            p.text('reason', m - 450, 504, 900, 64, '', 22, 'text_dim', align='c', wrap=True)
            scale(p, 'progress', m - 260, 460, 520, 40)
            p.button('retry', m - 170, 590, 340, 'st_mods_retry', 56, 'button_primary')
        # the open list of tags: the twelve of the authors and the one the game gives
        tags_w = 220
        tags_h = 13 * 40 + 16
        with p.node('tag_list', POST + list_w - 12 - tags_w, top + 58, tags_w, tags_h, shape='menu'):
            scroll(p, 'list', 12, 8, tags_w - 16, tags_h - 16, 0)
            with p.node('row', 0, 0, tags_w - 16 - SCROLL, 40):
                p.leaf('shape', style='check')
                p.leaf('text', text='', **p.font(20, False), align='l', vert_align='c', color='$text_dim')


def windows(p):
    mods(p)
    question(p)
    review(p)


def indicator(p):
    p.comment('CUISaveIndicator: a gas mask in a ring of ticks, the style hud_save of the theme. right, y, size and slide: the gap to '
              'the edge of the screen, the middle of the sign (384 when it is not given), its size and how far it slides in, of 768 '
              'lines. mask, badge: the mask and the tick as shares of the sign; arc: the running part of the ring, radians; the rest '
              'are seconds')
    p.leaf('save_indicator', right=24.18, size=39.82, slide=24, mask=0.56, badge=0.4, arc=2.2, enter=0.25, spin=1.1, close=0.25,
           badge_in=0.3, shake=0.45, hold=1.6, hold_failed=3, exit=0.4)


def under(root, names):
    return [root] + ['%s:%s' % (root, name) for name in names.split()]


if __name__ == '__main__':
    released = under('main', 'caption installed version theme changes changes_text action cancel')
    layout.write('ui_update.xml', update, keeps=released + under('main', 'size progress error'))
    layout.write('ui_update_major.xml', major, keeps=released + ['main:disable_checks'])
    layout.write('ui_content.xml', content, keeps=under('main', 'caption size progress error action exit'))
    layout.write('ui_bug_report.xml', report, keeps=under(
        'main', 'caption title description title_label description_label attach_dump attach_label submit cancel status progress'))
    layout.write('ui_first_choices.xml', first_choices, keeps=under('main', 'caption done colors'))
    for kind, buttons in (('yes_no', 'button_yes button_no'), ('ok', 'button_ok')):
        layout.write('message_box_sys_%s.xml' % kind, message, kind=kind, keeps=under('message_box_sys_' + kind, 'message_text ' + buttons))
    layout.write('ui_mods.xml', windows, keeps=under(
        'main', 'tab_installed tab_browser protect versions update_all toolbar toolbar:search toolbar:search_hint toolbar:sort list '
        'list_status row row:thumb row:initial row:name row:meta row:tags row:star row:rating details details:thumb details:initial details:name '
        'details:author details:tags details:star details:rating details:status details:vt details:vt_check details:vt_report '
        'details:primary details:toggle details:remove details:link details:network details:body details:body_text details:body_note '
        'details:reviews_head:title details:reviews_head:write details:review:star details:review:head details:review:text '
        'details:body_rule back') +
        under('prompt', 'caption text input cancel accept') + under('review', 'caption star name text status cancel send'))
    # it is measured from the edge of the screen: one file for every format
    with open(os.path.join(layout.ROOT, 'ui_save_indicator.xml'), 'w', encoding='utf-8', newline='\n') as f:
        f.write(layout.build(indicator, False))
