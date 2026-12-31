// Copyright (c) 2026 Grizzly
// Released under the MIT licence, see License.txt
//
// The window of things over made-up ones, for the table of screens (Screens.cpp): each of its modes, a box, a barter, an
// empty bag.
#pragma once

class CUIWindow;

CUIWindow* make_container();
CUIWindow* make_container_one();
CUIWindow* make_inventory();
CUIWindow* make_inventory_empty();
CUIWindow* make_inventory_search();
CUIWindow* make_inventory_box();
CUIWindow* make_inventory_trade();
CUIWindow* make_inventory_barter();
CUIWindow* make_inventory_bench();
