// Copyright (c) 2026 Grizzly
// Released under the MIT licence, see License.txt

#pragma once

// Where a button of a PDA interface puts its icon and its caption, in canvas units from the button's corner. Another program
// that draws the same layout is held to the same cases (src/tests/data/rules/pda_buttons.json).

#include "xrCore/Tuning.h"

#include <algorithm>

namespace PdaButton
{
// configs\engine\pda_buttons.ltx
struct Look
{
    float margin, gap, stacked_apart;

    void Read(const Tuning::Section& in)
    {
        in(margin, "margin");
        in(gap, "gap");
        in(stacked_apart, "stacked_apart");
    }
};
inline const Tuning::Table<Look> g_look{"engine_pda_buttons"};

struct Box
{
    float left{}, top{}, right{}, bottom{};
};

struct Place
{
    Box icon;
    Box caption;
    bool stacked{}; // the icon stands over a centred caption, which begins at the top of its box
};

struct Button
{
    float width{}, height{};
    float icon_size{};
    bool icon{}, caption{};
    char align{'l'}, valign{'c'}; // of the caption: l c r, t c b
};

inline Place place(const Button& button)
{
    const auto& [margin, gap, stacked_apart] = *g_look;
    Place out;
    out.stacked = button.icon && button.caption && button.align == 'c' && button.valign != 'c';
    const float pad = button.align != 'c' ? margin : 0.f;
    out.caption = {pad, out.stacked ? button.height * 0.5f + stacked_apart : 0.f, button.width - pad, button.height};
    if (!button.icon)
        return out;
    const float side = std::min({button.icon_size, button.width, button.height});
    const bool centred = !button.caption || out.stacked;
    const float x = centred ? (button.width - side) * 0.5f : margin;
    const float y = out.stacked ? button.height * 0.5f - side + stacked_apart : (button.height - side) * 0.5f;
    out.icon = {x, y, x + side, y + side};
    if (!centred)
        out.caption.left = out.icon.right + gap;
    return out;
}
} // namespace PdaButton
