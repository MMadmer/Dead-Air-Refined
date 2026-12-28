// Copyright (c) 2026 Grizzly
// Released under the MIT licence, see License.txt

#include "pch.hpp"
#include "xrInterface/Views/Hud/UIHudLook.h"

#include "xrEngine/GameFont.h"
#include "xrUICore/Lines/UILines.h"

u32 g_hud_vitals = u32(EHudVitals::Needed);
int g_hud_belt = 0;
int g_hud_safe_area = 0;

namespace ui::hud_look
{
u32 Color(pcstr name, u32 otherwise)
{
    UITheme::Color(name, otherwise);
    return otherwise;
}

u32 Faded(u32 color, float alpha) { return subst_alpha(color, u32(iFloor(color_get_A(color) * alpha))); }

SUIShapeStyle Sign(SUIShapeStyle::Kind kind, u32 color, float alpha)
{
    SUIShapeStyle style;
    if (const SUIShapeSkin* const skin = UITheme::Skin("hud_sign"))
        style = skin->looks[SUIShapeSkin::Normal];
    style.kind = kind;
    style.fill = Faded(color, alpha);
    style.line = Faded(style.line, alpha);
    return style;
}

void Haze(const Frect& rect, float alpha)
{
    const SUIShapeSkin* const skin = UITheme::Skin("hud_haze");
    if (!skin)
        return;
    SUIShapeStyle style = skin->looks[SUIShapeSkin::Normal];
    style.fill = Faded(style.fill, alpha);
    UIShape::Draw(rect, style);
}

Frect Square(const Fvector2& centre, float size)
{
    const float half = size * 0.5f, half_x = half * UICore::get_current_kx();
    return {{centre.x - half_x, centre.y - half}, {centre.x + half_x, centre.y + half}};
}

float WidthOf(CUIStatic& window)
{
    CUILines& words = *window.TextItemControl();
    if (!words.GetFont() || !words.GetText() || !words.GetText()[0])
        return 0.f;
    float width = words.GetFont()->SizeOf_(words.GetText());
    UI().ClientToScreenScaledWidth(width);
    return width;
}

Frect PlaceOf(CUIStatic& window)
{
    CUILines& words = *window.TextItemControl();
    Frect rect;
    window.GetAbsoluteRect(rect);
    const float width = std::min(WidthOf(window), rect.width());
    float height = words.GetFont() ? words.GetFont()->CurrentHeight_() : 0.f;
    UI().ClientToScreenScaledHeight(height);
    const Fvector2 offset = words.GetTextOffset();

    float x = rect.lt.x + offset.x;
    if (words.GetTextAlignment() == CGameFont::alCenter)
        x += (rect.width() - width) * 0.5f;
    else if (words.GetTextAlignment() == CGameFont::alRight)
        x += rect.width() - width;
    float y = rect.lt.y + offset.y;
    if (words.GetVTextAlignment() == valCenter)
        y += (rect.height() - height) * 0.5f;
    else if (words.GetVTextAlignment() == valBottom)
        y += rect.height() - height;
    return {{x, y}, {x + width, y + height}};
}

void Inset(CUIWindow& root, float share)
{
    // Which edge a piece belongs to is told by the third of the screen its middle lies in.
    const auto side = [](float middle, float screen)
    { return middle < screen / 3.f ? 1.f : middle > screen * 2.f / 3.f ? -1.f : 0.f; };
    for (CUIWindow* const piece : root.GetChildWndList())
    {
        Frect rect;
        piece->GetAbsoluteRect(rect);
        if (rect.width() >= UI_BASE_WIDTH - 1.f && rect.height() >= UI_BASE_HEIGHT - 1.f)
        {
            Inset(*piece, share);
            continue;
        }
        Fvector2 middle;
        rect.getcenter(middle);
        piece->MoveWndDelta({side(middle.x, UI_BASE_WIDTH) * share * UI_BASE_WIDTH,
            side(middle.y, UI_BASE_HEIGHT) * share * UI_BASE_HEIGHT});
    }
}

float KeepSafe(CUIWindow& root, int& kept)
{
    if (kept == g_hud_safe_area)
        return 0.f;
    const float share = float(g_hud_safe_area - std::exchange(kept, g_hud_safe_area)) * 0.01f;
    Inset(root, share);
    return share;
}
} // namespace ui::hud_look

void CUIHudText::Draw()
{
    if (const Frect place = ui::hud_look::PlaceOf(*this); place.width() > 0.f)
        ui::hud_look::Haze(place, color_get_A(GetTextColor()) / 255.f);
    CUIStatic::Draw();
}
