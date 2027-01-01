// Copyright (c) 2026 Grizzly
// Released under the MIT licence, see License.txt
#pragma once

#include "xrCore/Tuning.h"

namespace ui
{
// What a part of a window is where its layout does not say: configs\engine\control_defaults.ltx
struct ControlDefaults
{
    shared_str font, tick_picture;
    s32 letters_most, drop_list_rows, circle_sectors, spin_most;
    float list_row, slider_step, spin_step, scroll_bar, scroll_bar_thumb, scroll_hold;

    void Read(const Tuning::Section& in)
    {
        in(font, "font");
        in(tick_picture, "tick_picture");
        in(letters_most, "letters_most", 1);
        in(list_row, "list_row");
        in(slider_step, "slider_step");
        in(drop_list_rows, "drop_list_rows", 1);
        in(circle_sectors, "circle_sectors", 1);
        in(spin_most, "spin_most");
        in(spin_step, "spin_step");
        in(scroll_bar, "scroll_bar");
        in(scroll_bar_thumb, "scroll_bar_thumb");
        in(scroll_hold, "scroll_hold");
    }
};
inline const Tuning::Table<ControlDefaults> g_control_defaults{"engine_control_defaults"};
} // namespace ui
