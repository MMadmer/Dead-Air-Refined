// Copyright (c) 2026 Grizzly
// Released under the MIT licence, see License.txt
//
// How a thing looks in a cell, in every window that shows one (configs\engine\item_cells.ltx).
#pragma once

#include "xrCore/Tuning.h"

#include <array>

struct ItemCellLook
{
    float wear_steps, portion_step, plate_around;
    int portions_counted, scale_portions;
    u32 hold_to_carry, pale;
    Fvector2 carried_shade;
    std::array<shared_str, 3> wear_colors;
    void Read(const Tuning::Section& in)
    {
        in(wear_steps, "wear_steps", 1.f);
        in(wear_colors, "wear_colors");
        in(portions_counted, "portions_counted");
        in(portion_step, "portion_step");
        in(scale_portions, "scale_portions", 1);
        in(plate_around, "plate_around");
        in(pale, "pale", 0, 255);
        in(hold_to_carry, "hold_to_carry");
        in(carried_shade, "carried_shade");
    }
};
inline const Tuning::Table<ItemCellLook> g_item_cell_look{"engine_item_cells"};

// The condition over which a scale is of the first colour and of the second: the cards of things ask the same.
struct ItemWornFrom
{
    std::array<float, 2> from;
    void Read(const Tuning::Section& in) { in(from, "worn_from"); }

    template <typename T>
    const shared_str& ColorOf(T condition, T whole) const
    {
        const auto& colors = g_item_cell_look->wear_colors;
        return float(condition) > from[0] * float(whole) ? colors[0] : float(condition) > from[1] * float(whole) ? colors[1] : colors[2];
    }
};
inline const Tuning::Table<ItemWornFrom> g_item_worn_from{"engine_item_card"};
