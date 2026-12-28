# The card of a lesson (CUILessonCard): ui_lesson.xml for 4:3 and _16 for 16:9.
#
#   python tools\ui\lessons_layout.py
import layout

CARD_W, CARD_H = 460, 118
SAFE = 80  # from the edge of the screen
PICTURE_W, PICTURE_H = 380, 172
ABOVE = 182  # what a picture adds to the card


def ledge(p):
    """A man, his way up in the air and the ledge he comes to; 3.1 metres high."""
    metre = (PICTURE_H - 8) / 3.1
    ground = PICTURE_H - 8
    wall = PICTURE_W * .56
    top = ground - 1.9 * metre
    left, up = 40, 22

    def spot(x, y, w, h, color):
        with p.node('auto_static', x, y, w, h):
            p.leaf('shape', fill='$' + color)

    for x in range(0, int(wall) - 8, 12):
        spot(left + x, up + ground, 8, 3, 'text_muted')
    p.plain(left + wall, up + top, PICTURE_W - wall, ground - top + 8, 'net')
    spot(left + wall - 4, up + top - 4, PICTURE_W - wall + 4, 5, 'text')
    points = ((1.75 * metre, ground - 1.25 * metre), (wall - 1.3 * metre, top - 1.0 * metre), (wall + .4 * metre, top - .5 * metre))
    for i in range(11):
        t = i / 10
        at = [(1 - t) ** 2 * a + 2 * t * (1 - t) * b + t * t * c for a, b, c in zip(*points)]
        spot(left + at[0] - 2, up + at[1] - 2, 4, 4, 'text_dim')
    p.sign('auto_static', left + 14, up + ground - 1.75 * metre, 1.75 * metre, 'stand', color='text_dim')
    p.sign('auto_static', left + wall + 40, up + top - 1.15 * metre, 1.12 * metre, 'crouch')


def card(p):
    p.comment('The card of a lesson, at the upper right. The table of the lessons is ui_lessons.xml. picture_<name>: a picture '
              'above the words, of auto_static; the card grows by its height. A lesson whose picture is not here names a '
              'texture, and the node picture is where it lies.')
    with p.node('lesson', p.W - SAFE - CARD_W, 112, CARD_W, CARD_H, shape='lesson'):
        with p.node('picture_ledge', 0, 0, CARD_W, ABOVE):
            ledge(p)
        with p.node('picture', 40, 22, PICTURE_W, ABOVE - 22, stretch='1'):
            pass
        p.comment('counted from the lower edge of the picture; the words move away from more buttons than one')
        p.leaf('keys', 40, 28, 44, 44)
        p.head('title', 100, 22, 270, 30, size=26)
        p.text('words', 100, 55, 270, 26, size=19, color='text_dim', wrap=True)
        p.leaf('sign', CARD_W - 84, 28, 44, 44, fill='$text_muted')


if __name__ == '__main__':
    layout.write('ui_lesson.xml', card)
