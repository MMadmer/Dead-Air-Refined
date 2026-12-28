# What a cell of things shows over the picture (CUICellItem): actor_menu_cell.xml for 4:3 and _16 for 16:9. A mod that has
# these nodes in its actor_menu_item.xml, where Dead Air kept them, is asked first.
#
#   python tools\ui\cells_layout.py
import layout

SIDE = 76   # the longest comb of wear; a narrower cell cuts it
FOOT = 6    # of its brackets
HIGH = 7


def cells(p):
    p.comment('how many lie in the cell: it keeps to the right lower corner, x and y are its margins; it grows with the number')
    with p.node('cell_item_text', 3, 3, 23, 22, stretch=1):
        p.leaf('shape', style='badge')
        p.words('', 18, align='c')

    p.comment('something is built into it')
    with p.node('cell_item_upgrade', 5, 5, 20, 20, stretch=1):
        p.leaf('shape', kind='upgrade', fill='#000000CC')
        with p.node('auto_static', -1, -1, 20, 20, stretch=1):
            p.leaf('shape', kind='upgrade', fill='$accent')

    p.comment('how worn it is: a comb between two brackets at the left lower corner, x and y are its margins. Its colours are '
              'those of the theme - good, warn, bad; min_color, middle_color and max_color here would take their place.')
    inner = SIDE - 2 * FOOT
    with p.node('condition_progress_bar', 3 + FOOT, 5, inner, HIGH - 3, horz=1, min=0, max=1, pos=1):
        with p.node('background', 0, 0, inner, HIGH - 3):
            for x, y, w, h in ((-FOOT, -1, 2, HIGH), (-FOOT, HIGH - 2, FOOT, 1), (inner + FOOT - 2, -1, 2, HIGH), (inner, HIGH - 2, FOOT, 1)):
                with p.node('auto_static', x, y, w, h, stretch=1):
                    p.leaf('shape', fill='$text_muted#CC')
        with p.node('progress'):
            p.leaf('shape', style='wear')


if __name__ == '__main__':
    layout.write('actor_menu_cell.xml', cells, keeps=['cell_item_text', 'cell_item_upgrade', 'condition_progress_bar'])
