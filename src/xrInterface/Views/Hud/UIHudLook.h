// Copyright (c) 2026 Grizzly
// Released under the MIT licence, see License.txt
//
// What the parts of the HUD are drawn with: signs and words over the world, each with a soft shade under it, and nothing
// around them.
#pragma once

#include "xrUICore/Static/UIShape.h"
#include "xrUICore/Static/UIStatic.h"

// hud_vitals: when health and stamina are seen.
enum class EHudVitals : u32
{
    Always,
    Needed, // while they change, and while there is little left
    ByKey,  // while the key of the tasks is held
    Never
};
extern u32 g_hud_vitals;
// hud_belt: the artefacts he wears. hud_safe_area: hundredths of the screen kept free along its edges.
extern int g_hud_belt, g_hud_safe_area;

namespace ui::hud_look
{
// Of the theme's look "hud_sign", `kind` in `color`; `alpha` is of the shade as well.
SUIShapeStyle Sign(SUIShapeStyle::Kind kind, u32 color, float alpha = 1.f);
// The soft shade under words, wider than `rect` by itself.
void Haze(const Frect& rect, float alpha = 1.f);

// A colour of the theme.
u32 Color(pcstr name, u32 otherwise = 0xFFFFFFFF);
// `color` with `alpha` of its own opacity left.
u32 Faded(u32 color, float alpha);

// A square of `size` round `centre`, upright on the screen.
Frect Square(const Fvector2& centre, float size);
// How wide the words of `window` are, in its own units, and where they stand on the screen.
float WidthOf(CUIStatic& window);
Frect PlaceOf(CUIStatic& window);

// Moves the pieces of `root` away from the edges they stand at by `share` of the screen; one that covers the screen only
// holds pieces. A negative share moves them back.
void Inset(CUIWindow& root, float share);
// The same as hud_safe_area has it now; `kept` is how much of the screen `root` keeps free. Answers the share it moved by.
float KeepSafe(CUIWindow& root, int& kept);
} // namespace ui::hud_look

// Words over the world.
class CUIHudText final : public CUIStatic
{
public:
    explicit CUIHudText(pcstr name) : CUIStatic(name) {}

    void Draw() override;
    pcstr GetDebugType() override { return "CUIHudText"; }
};
