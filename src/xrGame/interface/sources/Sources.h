// Copyright (c) 2026 Grizzly
// Released under the MIT licence, see License.txt
//
// The game's side of the view models (src/xrInterface/Model): each source writes what is true now into its models and sets
// what their commands do. They are attached while the game's interface is up.
#pragma once

namespace sources
{
// the quiet HUD, its messages
void attach_hud();
void detach_hud();
// the wheel of weapons
void attach_wheel();
void detach_wheel();
// things: cells, hints of items, comparison
void attach_items();
void detach_items();
// the cards of things and things side by side
void attach_item_details();
void detach_item_details();
// the bag, the trade, the search, the hotkeys
void attach_inventory();
void detach_inventory();
// the window of a container
void attach_container();
void detach_container();
// the order of the grids, the merging and the cutting of things, the scripts' buttons over a grid
void attach_inventory_tools();
void detach_inventory_tools();
// the upgrades and the workshops
void attach_workshop();
void detach_workshop();
// the map and its marks
void attach_map();
void detach_map();
// the PDA itself: the clock, the glass, the device, the page of a module
void attach_pda();
void detach_pda();
// the pages of the PDA: tasks, ranks, relations, contacts, the encyclopaedia, the journal
void attach_pda_pages();
void detach_pda_pages();
// the talk, the sleep, the questions of the game
// The scripts begin anew: another game was loaded.
void forget_scripts();

void attach_talk();
void detach_talk();
// the main menu
void attach_menu();
void detach_menu();
// the options
void attach_options();
void detach_options();
// the lessons
void attach_lessons();
void detach_lessons();
// the scenes of game_tutorials.xml: they come without a game too, so it is attached once, by CGamePersistent
void attach_tutorials();
// the menu of debugging
void attach_debug();
void detach_debug();
// the photo mode
void attach_photo();
void detach_photo();

void attach();
void detach();
} // namespace sources
