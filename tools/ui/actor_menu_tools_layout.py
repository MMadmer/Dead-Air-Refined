# Writes configs\ui\actor_menu_tools.xml: the row over a grid of the inventory, the trade and the search
# (CUIInventoryToolbar). One file serves 4:3 and 16:9, so that a patch of a mod is written once.
#
#   python tools\ui\actor_menu_tools_layout.py
import os

import layout

FILTERS = [('all', 'grid'), ('weapons', 'pistol'), ('armour', 'helmet'), ('food', 'cutlery'), ('medicine', 'medkit'),
           ('artefacts', 'gem'), ('misc', 'gear')]


def side(px):
    """Lengths of the row are sides of squares: the engine squeezes the widths itself."""
    return layout.num(px * layout.U)


def tools(p):
    p.comment('''The row over every grid of things: the order they lie in, the kinds that are shown, the acts at the right end. The
         engine lays it into the free place above the grid, takes whole rows of cells off the top when that is too little,
         and shrinks all of it when it does not fit the width. Lengths are sides of squares; the engine squeezes the widths
         for a wide screen.

         size, spacing, gap   - the side of a button, the space between two, the space before the filters
         filters              - left: after the order; center: in the middle of the grid's width
         overhang             - how far the row reaches past both sides of the grid
         sign, sign_gap       - the signs of the gamepad's bumpers at both ends of the filters, their distance to them
         lift, margin         - how far the row may rise above the grid, the least space to what stands above it
         gap_below            - the space between the row and the grid
         glyph_inset          - the share of a button its pictogram leaves free on every side
         button               - the look of every button (shape: a style of ui_theme.xml, or a shape node); without it
                                button_texture, a texture with the endings _e, _h, _t, _d
         glyph                - the look of a pictogram
         glyph_color*         - its colour: normal, under the cursor, pressed or in force, not to be pressed
                                (value: #rrggbb[aa], $name of the theme, or r g b); without them, the colours the look of
                                the button gives its words
         glyph="..."          - a kind of the shader (ui_theme.xml lists them) or the name of a white texture
         sort                 - the button that puts the things together and in order; a hint for each grid
         sort_mode            - the list of orders beside it: its width; with a text node the field names the order,
                                without one it is an arrow alone; list and row are the looks of what it opens
         hint*                - ids of strings
         action               - a button at the right end, the first rightmost: action is what a hotkey of
                                inventory_hotkeys.xml could do (toggle_panel, compare, clear_picks,
                                script:module.function), panes the rows it is in (actor, loot, trader; actor alone by
                                default), instead_of the action whose place it takes while it can be pressed, in a row
                                that has no room for both. The key that does the same is added to the hint. A mod adds
                                its own with a patch of this file.''')
    with p.node('inventory_tools', size=side(42), spacing=side(2), gap=side(8), overhang=side(12), sign=side(30), sign_gap=side(6),
                lift=side(54), margin=side(2), gap_below=side(12), glyph_inset='0.2', filters='center'):
        p.leaf('button', shape='tool_button')
        p.leaf('glyph', shape='tool_glyph')
        p.leaf('sort', glyph='sort', hint_actor='st_da_inv_sort_actor', hint_loot='st_da_inv_sort_loot',
               hint_trader='st_da_inv_sort_trader')
        with p.node('sort_mode', width=side(22), hint='st_da_inv_order_hint', shape='tool_button'):
            p.leaf('list', shape='menu')
            with p.node('row', shape='menu_row'):
                p.leaf('text', font=p.font(20, False), align='l', vert_align='c')
        for name, glyph in FILTERS:
            p.leaf('filter_' + name, glyph=glyph, hint='st_da_inv_filter_' + name)
        p.leaf('action', action='toggle_panel', glyph='keyboard', hint='st_da_hk_button_hint')
        p.leaf('action', action='compare', glyph='scales', hint='st_da_cmp_button_hint', instead_of='toggle_panel')


with open(os.path.join(layout.ROOT, 'actor_menu_tools.xml'), 'w', encoding='utf-8', newline='\n') as f:
    f.write(layout.build(tools, False))
