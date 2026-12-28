# What the layouts of the new interface are written with: one description gives name.xml for 4:3 and name_16.xml for 16:9.
#
# Lengths are pixels of a screen 1080 lines high: 1920 across in 16:9, 1440 in 4:3. A layout file holds units of 768 lines
# and squeezes x into 1024; both are done on the way out. The parts below are those of the page of parts of the design: a
# window is drawn from them alone, so that all windows have one pane, one strip of hints and one size of button. A window lies
# over the game or the menu and never fills the screen to its edge: AIR is left free on every side.
#
#   import layout
#   def window(p):
#       with p.window('main', 1000, 640, 'st_title', posts=[600]) as inside:
#           p.button('btn_ok', inside.x + 20, inside.y + 20, 240, 'st_ok', style='button_primary')
#   layout.write('ui_name.xml', window, keeps=['main', 'main:btn_ok'])
#
#   python tools\ui\layout_preview.py ui_name.xml        draws what was written, as far as rectangles and words go
import contextlib
import os
import xml.etree.ElementTree as ET
from xml.sax.saxutils import escape, quoteattr

ROOT = os.path.normpath(os.path.join(os.path.dirname(os.path.abspath(__file__)), '..', '..', 'packaging', 'dead-air-x64',
                                     'compatibility', 'gamedata', 'configs', 'ui'))
U = 768 / 1080
PITCH = 1.28   # from a line of a text to the next, in heights of its letters

POST = 14    # the steel between the panes of a window; as much air is left round a window inside its own place
AIR = 54     # what every window leaves free at each edge of the screen: a twentieth of its height
BAR = 8      # the thin steel inside a pane
HEAD = 58    # the punched sheet behind a window's name
STRIP = 40   # the hints, on nothing under the lower edge of a window
CELL = 58    # a cell of the bag
BUTTON = 46
TAB = 44
FIELD = 42
CHECK = 28
TOOL = 42
SLIDER = 28
ROW = 40
SCROLL = 10  # a scroll bar beside its list

# The fonts that have the letters, by the size of their own pictures: a picture a module replaces is stretched the least.
SANS = 'letterica18'
STENCIL = {24: 'graffiti19', 31: 'graffiti22', 45: 'graffiti32', 78: 'graffiti50'}


def num(v):
    s = ('%.2f' % v).rstrip('0').rstrip('.')
    return '0' if s in ('-0', '') else s


class Room:
    """The free place inside a window or a pane, in its own coordinates."""

    def __init__(self, x, y, w, h):
        self.x, self.y, self.w, self.h = x, y, w, h
        self.right, self.bottom = x + w, y + h


class Page:
    def __init__(self, wide, root='w'):
        self.wide = wide
        self.W, self.H = self.across, self.high = (1920 if wide else 1440), 1080
        self.kx = 0.75 if wide else 1.0
        self.root = root
        self.out, self.depth = [], 1
        self.off, self.inside = (0, 0), 0

    # ---- nodes
    def rect(self, x, y, w, h):
        return 'x="%s" y="%s" width="%s" height="%s"' % (num(x * U * self.kx), num(y * U), num(w * U * self.kx), num(h * U))

    def placed(self, x, y, w, h):
        off = (0, 0) if self.inside else self.off
        return self.rect(x + off[0], y + off[1], w, h)

    @contextlib.contextmanager
    def moved(self, x, y, w=None, h=None):
        """What is laid on the screen here counts from (x, y); w, h: the size its describer takes for that of the screen."""
        was = self.off, self.W, self.H
        self.off, self.W, self.H = (x, y), w or self.W, h or self.H
        yield
        self.off, self.W, self.H = was

    def aired(self, side=AIR):
        """The largest window there is: its describer has the screen without the air at its edges, the pane lies POST inside."""
        return self.moved(side - POST, AIR - POST, self.W - 2 * (side - POST), self.H - 2 * (AIR - POST))

    @property
    def screen(self):
        """The whole screen, from where places are counted now: for a node of the game that always covered it."""
        return -self.off[0], -self.off[1], self.across, self.high

    @contextlib.contextmanager
    def whole(self, tag, **attrs):
        """A node over the whole screen; places inside are counted as those outside it."""
        self.raw('<%s %s%s>' % (tag, self.rect(0, 0, self.across, self.high), self.attrs(attrs)))
        self.depth += 1
        yield
        self.depth -= 1
        self.raw('</%s>' % tag)

    def raw(self, line):
        self.out.append('    ' * self.depth + line)

    def comment(self, words):
        self.raw('<!-- %s -->' % words)

    @staticmethod
    def attrs(given):
        return ''.join(' %s=%s' % (k.rstrip('_'), quoteattr(str(v))) for k, v in given.items() if v is not None)

    @contextlib.contextmanager
    def node(self, tag, x=None, y=None, w=None, h=None, **attrs):
        """A node others lie in; their places are counted from its corner."""
        place = '' if x is None else ' ' + self.placed(x, y, w, h)
        self.raw('<%s%s%s>' % (tag, place, self.attrs(attrs)))
        self.depth += 1
        self.inside += x is not None
        yield
        self.inside -= x is not None
        self.depth -= 1
        self.raw('</%s>' % tag)

    def leaf(self, tag, x=None, y=None, w=None, h=None, text=None, **attrs):
        place = ' ' + self.placed(x, y, w, h) if x is not None else ' y="%s"' % y if y is not None else ''
        if attrs.get('complex_mode') and 'font_size' in attrs:
            attrs.setdefault('line_height', num(float(attrs['font_size']) * PITCH))
        if text is None:
            self.raw('<%s%s%s/>' % (tag, place, self.attrs(attrs)))
        else:
            self.raw('<%s%s%s>%s</%s>' % (tag, place, self.attrs(attrs), escape(text), tag))

    def plain(self, x, y, w, h, shape, **attrs):
        """A decoration: nothing asks for it, a mod may add to it or take it away."""
        self.leaf('auto_static', x, y, w, h, shape=shape, **attrs)

    # ---- words
    def font(self, size, stencil):
        """The letters of a text: `size` is of the em, in pixels of the design."""
        return {'font': STENCIL[min(STENCIL, key=lambda s: abs(s - size))] if stencil else SANS, 'font_size': num(size * U)}

    def raw_font(self, size, stencil):
        """The same for a line written by hand."""
        return ' '.join('%s="%s"' % one for one in self.font(size, stencil).items())

    def words(self, text='', size=20, color='text', align='l', valign='c', stencil=False, line=None, **attrs):
        """line: from a line of it to the next, for a text of many."""
        if attrs.get('complex_mode'):
            attrs['line_height'] = num((line or round(size * PITCH)) * U)
        self.leaf('text', text=text, **self.font(size, stencil), align=align, vert_align=valign,
                  color=None if color is None else '$' + color, **attrs)

    def text(self, tag, x, y, w, h, text='', size=20, color='text', align='l', valign='c', stencil=False, wrap=False, line=None, **attrs):
        many = attrs.pop('complex_mode', None) or wrap
        with self.node(tag, x, y, w, h, **attrs):
            self.words(text, size, color, align, 't' if wrap and valign == 'c' else valign, stencil, line, complex_mode=1 if many else None)

    def head(self, tag, x, y, w, h, text='', size=28, **attrs):
        """A name, a sum: the stencil letters."""
        self.text(tag, x, y, w, h, text, size, stencil=True, **attrs)

    def dial(self, tag, x, y, size, low=0):
        """The time that is left: a ring of ticks that goes out, the number in it, so much lower than the middle."""
        with self.node(tag, x, y, size, size):
            self.leaf('shape', kind='dial', fill='$text#CC', line='$text#2E', segment=num(4.4 * U), border=num(6 * U))
            self.words(size=17, align='c', y=num(low * U))

    # ---- steel
    def post(self, x, y, h):
        self.plain(x, y, POST, h, 'post')

    def rail(self, x, y, w):
        self.plain(x, y, w, POST, 'rail')

    def bar(self, x, y, w):
        self.plain(x, y, w, BAR, 'bar')

    def rule(self, x, y, w):
        self.plain(x, y, w, 1.5, 'rule')

    # ---- windows
    def pane(self, x, y, w, h):
        """The body of a window: dark glass over what lies behind it, and its shadow."""
        self.plain(x - 11, y - 8, w + 22, h + 22, 'shadow')
        self.plain(x, y, w, h, 'case')

    @contextlib.contextmanager
    def window(self, tag, w, h, title=None, x=None, y=None, posts=(), rails=(), hints=True, shade=None, title_tag='caption',
               title_h=HEAD, whole=False, **attrs):
        """A window: a pane, its name on the punched sheet, the hints under it. Its node covers the window with the air round
        the pane, or the whole screen (whole=True, for a node of the game that always did); what is laid inside counts from
        the corner of the window either way when it is placed by the room this gives. posts, rails: offsets of the steel."""
        x = (self.W - w) / 2 if x is None else x
        y = (self.H - h) / 2 if y is None else y
        ox, oy = (x, y) if whole else (0, 0)
        frame = (0, 0, self.W, self.H) if whole else (x, y, w, h)
        with self.node(tag, *frame, **attrs):
            if shade:
                self.plain(-x + ox, -y + oy, self.W, self.H, shade)
            foot = h - POST - STRIP - BAR if hints else h - POST
            self.pane(ox + POST, oy + POST, w - 2 * POST, foot - POST)
            top = POST
            if title is not None:
                self.plain(ox + POST, oy + POST, w - 2 * POST, title_h, 'net')
                self.head(title_tag, ox + POST + 22, oy + POST, w - 2 * POST - 44, title_h, title, 30)
                self.bar(ox + POST, oy + POST + title_h, w - 2 * POST)
                top += title_h + BAR
            if hints:
                self.leaf('hint_strip', ox + POST, oy + h - POST - STRIP, w - 2 * POST, STRIP)
            for at in rails:
                self.rail(ox + POST, oy + at, w - 2 * POST)
            for at in posts:
                self.post(ox + at, oy + top, foot - top)
            yield Room(ox + POST, oy + top, w - 2 * POST, foot - top)

    # ---- controls
    def button(self, tag, x, y, w, words='', h=BUTTON, style='button', size=24, hint=None, **attrs):
        with self.node(tag, x, y, w, h, hint=hint, **attrs):
            self.leaf('shape', style=style)
            self.leaf('text', text=words, **self.font(size, True), align='c', vert_align='c')

    def tool(self, tag, x, y, glyph, size=TOOL, style='tool_button', hint=None, **attrs):
        """A square button with a sign: a kind of xms_ui_shape."""
        with self.node(tag, x, y, size, size, hint=hint, **attrs):
            self.leaf('shape', style=style)
            self.sign('auto_static', size * .22, size * .22, size * .56, glyph)

    def sign(self, tag, x, y, size, kind, color='text', **attrs):
        """A sign alone, a kind of xms_ui_shape; those drawn by a line take its width."""
        with self.node(tag, x, y, size, size):
            self.leaf('shape', kind=kind, fill='$' + color, border=2 if kind in ('search', 'check', 'cross', 'chevron') else None, **attrs)

    def check(self, tag, x, y, w, words='', size=20, **attrs):
        with self.node(tag, x, y, w, CHECK, **attrs):
            self.leaf('shape', style='check')
            self.leaf('text', text=words, **self.font(size, False), align='l', vert_align='c', color='$text')

    def well(self, x, y, w, h):
        """The dark hollow a list or a page of text lies in."""
        self.plain(x, y, w, h, 'inset')


def paths(root, at=''):
    for child in root:
        if isinstance(child.tag, str):
            here = at + child.tag
            yield here
            yield from paths(child, here + ':')


def build(describe, wide, root='w', under_mods='whole', script=None, **given):
    page = Page(wide, root)
    describe(page, **given)
    return '<?xml version="1.0" encoding="utf-8"?>\n<!-- Written by tools\\ui\\%s: change it there. -->\n<%s under_mods="%s"%s>\n%s\n</%s>\n' % (
        os.path.basename(describe.__globals__.get('__file__', 'layout.py')), root, under_mods,
        ' script="%s"' % script if script else '', '\n'.join(page.out), root)


def write(name, describe, keeps=(), root='w', under_mods='whole', script=None, **given):
    """Both files of a layout. keeps: the paths of nodes sources, scripts and patches of modules ask for ('main:btn_ok');
    a layout that lost one is not written. under_mods: how it lies under a mod's version of the file, as one window or by
    its nodes; script: whose window it is, when a mod's script brings its own layout (src/xrCore/XML/XmlLayers.h)."""
    for wide in (False, True):
        text = build(describe, wide, root, under_mods, script, **given)
        have = set(paths(ET.fromstring(text.split('\n', 1)[1])))
        lost = [k for k in keeps if k not in have]
        if lost:
            raise SystemExit('%s (%s) lost what is asked of it: %s' % (name, '16:9' if wide else '4:3', ', '.join(lost)))
        with open(os.path.join(ROOT, name.replace('.xml', '_16.xml') if wide else name), 'w', encoding='utf-8', newline='\n') as f:
            f.write(text)
