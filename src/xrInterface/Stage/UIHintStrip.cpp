// Copyright (c) 2026 Grizzly
// Released under the MIT licence, see License.txt

#include "pch.hpp"
#include "xrInterface/Stage/UIHintStrip.h"

#include "xrInterface/Stage/UIDialogHolder.h"
#include "xrInterface/Stage/UIDialogWnd.h"
#include "xrCore/Tuning.h"
#include "xrUICore/Static/UIPadGlyph.h"
#include "xrUICore/Static/UIShape.h"

namespace
{
struct StripLook
{
    float sign, between, gap, edge, shade;

    void Read(const Tuning::Section& in)
    {
        in(sign, "sign");
        in(between, "between");
        in(gap, "gap");
        in(edge, "edge");
        in(shade, "shade");
    }
};
const Tuning::Table<StripLook> g_strip{"engine_hint_strip"};

float width_of(const SHint& hint)
{
    const float kx = UI().get_current_kx(), sign = g_strip->sign;
    return UIPadGlyph::HintWidth(hint.key, StringTable().translate(hint.words).c_str(), sign) +
        (hint.with ? UIPadGlyph::Width(hint.with, sign) + g_strip->between * kx : 0.f);
}

float draw(const SHint& hint, Fvector2 at)
{
    const float from = at.x, kx = UI().get_current_kx(), sign = g_strip->sign;
    if (hint.with)
    {
        const float first = UIPadGlyph::Width(hint.key, sign);
        UIPadGlyph::Draw(hint.key, {at.x + first * 0.5f, at.y}, sign);
        at.x += first + g_strip->between * kx;
    }
    at.x += UIPadGlyph::DrawHint(hint.with ? hint.with : hint.key, StringTable().translate(hint.words).c_str(), at, sign);
    return at.x - from;
}
} // namespace

void CUIHintStrip::Show(xr_vector<SHint>&& hints)
{
    std::ranges::stable_sort(hints, {}, &SHint::order);
    Change(m_hints, hints);
}

float CUIHintStrip::Length() const
{
    const float kx = UI().get_current_kx();
    float length = g_strip->edge * 2.f * kx;
    for (const SHint& hint : m_hints)
        length += width_of(hint) + (&hint != &m_hints.back() ? g_strip->gap * kx : 0.f);
    return length;
}

template <class Visit>
void CUIHintStrip::Each(Visit&& visit) const
{
    const float kx = UI().get_current_kx(), edge = g_strip->edge, gap = g_strip->gap;
    float right = 0.f;
    for (const SHint& hint : m_hints)
        right += hint.left ? 0.f : width_of(hint) + gap * kx;

    float left = edge * kx;
    float rest = GetWidth() - edge * kx - right + gap * kx;
    for (const SHint& hint : m_hints)
    {
        float& at = hint.left ? left : rest;
        const float width = width_of(hint);
        visit(hint, at, width);
        at += width + gap * kx;
    }
}

void CUIHintStrip::Draw()
{
    CUIWindow::Draw();

    Frect rect;
    GetAbsoluteRect(rect);

    // The words lie on nothing; a soft shade under each end of the strip keeps them readable over a bright scene.
    if (const SUIShapeSkin* const shade = UITheme::Skin("hint_shade"))
    {
        const float around = g_strip->shade;
        const float kx = UI().get_current_kx();
        for (const bool left : {true, false})
        {
            Fvector2 span{flt_max, -flt_max};
            Each([&](const SHint& hint, float at, float width)
            {
                if (hint.left == left)
                    span.set(std::min(span.x, at), std::max(span.y, at + width));
            });
            const float middle = (rect.lt.y + rect.rb.y) * 0.5f, half = g_strip->sign * 0.5f + around;
            if (span.x < span.y)
                UIShape::Draw(Frect().set(rect.lt.x + span.x - around * kx, middle - half, rect.lt.x + span.y + around * kx, middle + half),
                    shade->looks[SUIShapeSkin::Normal]);
        }
    }
    Each([&](const SHint& hint, float at, float) { draw(hint, {rect.lt.x + at, (rect.lt.y + rect.rb.y) * 0.5f}); });
}

bool CUIHintStrip::OnMouseDown(int mouse_btn)
{
    if (mouse_btn != MOUSE_1)
        return false;
    int key = 0;
    Each([&](const SHint& hint, float at, float width)
    {
        if (cursor_pos.x >= at && cursor_pos.x <= at + width)
            key = hint.key;
    });
    auto* window = smart_cast<CUIDialogWnd*>(GetTop());
    if (!key || key >= SDL_SCANCODE_COUNT || !window || !window->GetHolder())
        return false;
    // The window may be closed by it: nothing of it is touched after.
    window->GetHolder()->IR_UIOnKeyboardPress(key);
    return true;
}
