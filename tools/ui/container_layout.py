# Writes configs\ui\actor_menu_container.xml (4:3) and _16.xml (16:9): the window of a container (CUIContainerWnd), whatever it
# holds. On the left what of the rucksack goes in, on the right the container and what lies in it.
#
#   python tools\ui\container_layout.py
import layout
from layout import BAR, CELL, HEAD, POST, SCROLL, STRIP, U

W, LEFT, BODY = 1108, 586, 566   # of the window, of its left pane, of both under the name
PICTURE = 214                    # how high the container stands over what lies in it


def cell(p):
    """The engine counts the sides of a cell in whole units."""
    return round(CELL * U * p.kx), round(CELL * U)


def looks(p, style=None):
    with p.node('cells', style=style):
        for look in ('item', 'selected', 'marked', 'related', 'blocked', 'drop', 'picked', 'dim'):
            p.leaf(look, style='cell_' + look)


def grid(p, tag, x, w, y, cols, rows):
    """A grid in the middle of a pane, its thin scroll bar behind the last column."""
    cw, ch = cell(p)
    across = cw * cols / (U * p.kx)
    with p.node(tag, x + (w - across) / 2, y, across + BAR + SCROLL, ch * rows / U, cell_width=cw, cell_height=ch, rows_num=rows,
                cols_num=cols, a=255, unlimited=1, group_similar=1, always_show_scroll=0, condition_progress_bar=1, scroll_profile='thin'):
        looks(p, 'cell_grid')


def window(p):
    with p.node('container_window', 0, 0, p.W, p.H):
        p.plain(0, 0, p.W, p.H, 'sys_shade')
        high = POST + HEAD + BAR + BODY + BAR + STRIP + POST
        with p.window('board', W, high, '', posts=[POST + LEFT]) as room:
            grid(p, 'fits', room.x, LEFT, room.y + 22, 9, 9)

            x, w = room.x + LEFT + POST, room.w - LEFT - POST
            p.leaf('picture', x + 24, room.y + 16, w - 48, PICTURE - 32)
            p.text('count', x + w - 24 - 160, room.y + PICTURE - 44, 160, 34, size=24, align='r')
            p.bar(x, room.y + PICTURE, w)
            below = room.y + PICTURE + BAR
            grid(p, 'inside', x, w, below + 22, 7, 5)
            p.comment('In place of the grid when the container holds one thing. A cell is as large as here, or as the thing leaves room for.')
            cw, ch = cell(p)
            with p.node('inside_one', x + 24, below + 22, w - 48, room.bottom - below - 44, cell_width=cw * 2, cell_height=ch * 2, rows_num=1,
                        cols_num=1, custom_placement=0, a=0, virtual_cells=1, vc_vert_align='c', vc_horiz_align='c'):
                looks(p)


if __name__ == '__main__':
    layout.write('actor_menu_container.xml', window, keeps=[
        'container_window', *('container_window:board:' + tag for tag in ('caption', 'count', 'picture', 'fits', 'inside', 'inside_one', 'hint_strip'))])
