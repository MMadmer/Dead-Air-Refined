// Copyright (c) 2026 Grizzly
// Released under the MIT licence, see License.txt
//
// The window of a container (CUIContainerWnd): what lies in it and what of the rucksack goes in. The game's side is
// xrGame/interface/sources/ContainerSource.cpp.
#pragma once

#include "xrInterface/Model/Items.h"

namespace ui
{
struct Container final : Model
{
    Field<ItemView> look{*this}; // the container; of no number: there is none to show
    Field<u32> most{*this};      // so many things go in
    List<ItemView> inside{*this};
    // Things of the rucksack that are of the kind; refused: there is no more room for this one.
    List<ItemView> fits{*this};

    Command<u16 /*container*/> open;
    // The window has gone.
    Command<> closed;
    // The only thing that may lie there gives its place to another.
    Command<u16 /*item*/> put, take;
};

Container& container();
} // namespace ui
