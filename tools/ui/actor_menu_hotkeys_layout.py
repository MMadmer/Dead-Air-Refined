# Writes configs\ui\actor_menu_hotkeys.xml (4:3) and its _16 twin (16:9): the panel of the hotkeys of the inventory, the
# trade, the search and the upgrades (CUIInventoryHotkeysPanel). It covers the equipment; in the inventory, where the
# equipment is what one acts on, it is a compartment of its own to the right of the case.
#
#   python tools\ui\actor_menu_hotkeys_layout.py
import layout

U, POST, BAR, STRIP = layout.U, layout.POST, layout.BAR, layout.STRIP
INSIDE = 1080 - 2 * POST - STRIP - BAR  # the height of a compartment of the case


def side(px):
    """Lengths that are no rectangles: the engine squeezes the widths itself."""
    return layout.num(px * U)


def panel(p):
    # The compartments of the case of actor_menu.xml: the equipment and the one after it.
    (equipment, width), (third, third_width) = ((720, 494), (1228, 494)) if p.wide else ((490, 462), (966, 460))
    p.comment('''The panel of the hotkeys (the keyboard button of the row over the bag); its lines are inventory_hotkeys.xml. The engine
         reads this file only when the actor_menu layout has no node of this name.

         x, y, width, height  - its place; a node place_inventory, place_trade, place_loot or place_upgrade gives it another
                                in that window, and what lies in such a node is drawn round the panel there
         row_height, group_gap - the height of a line, the space before a line of another group
         keys_width           - what the keys take before the words begin
         chip_height, chip_padding, chip_gap - the plate of a key, the space at both sides of its name and after a sign
         plus_width, slash_width - the space of the sign between two keys and of the one between two ways
         list, chip, plus, caption - the list, the look and the words of a key, the words of the signs, those of the deed
         title, close, rule   - a name, a button with a cross, a line under every row: none of them is needed''')
    with p.node('hotkeys_panel', equipment, POST, width, INSIDE, shape='case', row_height=side(58), group_gap=side(26),
                keys_width=side(234 if p.wide else 220), chip_height=side(36), chip_padding=side(11), chip_gap='0', plus_width=side(22),
                slash_width=side(30)):
        with p.node('place_inventory', third, POST, third_width, INSIDE):
            # As much of the case as the window without the panel does not have.
            p.plain(0, -POST, third_width + POST, p.H, 'case')
            p.plain(0, p.H - 2 * POST - STRIP, third_width, STRIP, 'strip')
            p.bar(0, INSIDE, third_width)
            p.plain(-POST, -POST, third_width + 2 * POST, POST, 'post')
            p.plain(-POST, p.H - 2 * POST, third_width + 2 * POST, POST, 'post')
            p.post(-POST, 0, INSIDE)
            p.post(third_width, -POST, p.H)
        p.leaf('list', 22, 11, width - 30, INSIDE - 22, always_show_scroll=0, scroll_profile='thin', right_ident=0, left_ident=0,
               top_indent=0, bottom_indent=0, vert_interval=0)
        with p.node('chip', shape='key_chip'):
            p.words(size=20, align=None, valign=None)
        with p.node('plus'):
            p.words(size=19, color='text_muted', align=None, valign=None)
        with p.node('caption'):
            p.words(size=21, align=None, valign=None)


layout.write('actor_menu_hotkeys.xml', panel, keeps=['hotkeys_panel', 'hotkeys_panel:list', 'hotkeys_panel:chip:text',
                                                     'hotkeys_panel:plus:text', 'hotkeys_panel:caption:text'])
