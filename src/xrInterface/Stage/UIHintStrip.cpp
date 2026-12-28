// Copyright (c) 2026 Grizzly
// Released under the MIT licence, see License.txt

#include "pch.hpp"
#include "xrInterface/Stage/UIHintStrip.h"

#include "xrInterface/Stage/UIDialogHolder.h"
#include "xrInterface/Stage/UIDialogWnd.h"
#include "xrUICore/Static/UIPadGlyph.h"

namespace
{
constexpr float Sign = 20.f, Between = 3.f, Gap = 18.f, Edge = 11.f;

float width_of(const SHint& hint)
{
    const float kx = UI().get_current_kx();
    return UIPadGlyph::HintWidth(hint.key, StringTable().translate(hint.words).c_str(), Sign) +
        (hint.with ? UIPadGlyph::Width(hint.with, Sign) + Between * kx : 0.f);
}

float draw(const SHint& hint, Fvector2 at)
{
    const float from = at.x, kx = UI().get_current_kx();
    if (hint.with)
    {
        const float first = UIPadGlyph::Width(hint.key, Sign);
        UIPadGlyph::Draw(hint.key, {at.x + first * 0.5f, at.y}, Sign);
        at.x += first + Between * kx;
    }
    at.x += UIPadGlyph::DrawHint(hint.with ? hint.with : hint.key, StringTable().translate(hint.words).c_str(), at, Sign);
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
    float length = Edge * 2.f * kx;
    for (const SHint& hint : m_hints)
        length += width_of(hint) + (&hint != &m_hints.back() ? Gap * kx : 0.f);
    return length;
}

template <class Visit>
void CUIHintStrip::Each(Visit&& visit) const
{
    const float kx = UI().get_current_kx();
    float right = 0.f;
    for (const SHint& hint : m_hints)
        right += hint.left ? 0.f : width_of(hint) + Gap * kx;

    float left = Edge * kx;
    float rest = GetWidth() - Edge * kx - right + Gap * kx;
    for (const SHint& hint : m_hints)
    {
        float& at = hint.left ? left : rest;
        const float width = width_of(hint);
        visit(hint, at, width);
        at += width + Gap * kx;
    }
}

void CUIHintStrip::Draw()
{
    CUIWindow::Draw();

    Frect rect;
    GetAbsoluteRect(rect);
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
