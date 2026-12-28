// Copyright (c) 2026 Grizzly
// Released under the MIT licence, see License.txt
#include "pch.hpp"
#include "UICanvas.h"

#include "ui_base.h"
#include "Static/UIPadGlyph.h"
#include "Windows/UIWindow.h"
#include "xrEngine/StringTable/StringTable.h"
#include "xrEngine/Text/FontFaces.h"
#include "xrEngine/xr_level_controller.h"
#include "xrEngine/xr_input.h"

int g_ui_compare = 0;

namespace
{
bool same(const Frect& a, const Frect& b)
{
    return a.lt.x == b.lt.x && a.lt.y == b.lt.y && a.rb.x == b.rb.x && a.rb.y == b.rb.y;
}

// How often one surface is compared, in frames.
constexpr u32 kCompared = 60;
} // namespace

Frect UICanvas::Cut()
{
    const auto& scissors = UI().m_Scissors;
    return scissors.empty() ? Frect().set(-1.f, -1.f, -1.f, -1.f) : scissors.top();
}

void UICanvas::Begin()
{
    if (std::exchange(s_frame, Device.dwFrame) == Device.dwFrame)
        return;

    CGameFont::Begin();

    static u32 refilled = 0, bindings = 0, language = u32(-1);
    static int device = -1;
    const int now = UIPadGlyph::InUse() ? int(pInput->GetGamepadFamily()) + 1 : 0;
    if (std::exchange(device, now) != now)
        Restyle();
    if (std::exchange(bindings, BindingsStamp()) != BindingsStamp())
        Restyle();
    if (std::exchange(language, CStringTable::LanguageID) != CStringTable::LanguageID)
        Restyle();
    if (std::exchange(refilled, FontFaces::Refilled()) != FontFaces::Refilled())
        Restyle();
}

bool UICanvas::Again(UIRecord& record, const Frect& rect)
{
    const Turn& turn = *s_turn;
    if (!turn.m_before || !record.stamp || record.around != turn.m_before || !same(record.rect, rect) || !same(record.cut, Cut()))
        return false;

    const UIMark from = turn.m_held + record.from, to = GEnv.UIRender->Mark();
    GEnv.UIRender->Take(from, from + record.size);
    record.from = to - turn.m_start;
    record.around = turn.m_now;
    return true;
}

UICanvas::Turn::Turn(CUIWindow* window, UIRecord& record)
    : m_outer(s_turn), m_window(window), m_record(record), m_now(++s_stamp), m_start(GEnv.UIRender->Mark()), m_unready(s_unready + CGameFont::Missed())
{
    if (m_outer && m_outer->m_before && record.stamp && record.around == m_outer->m_before)
    {
        m_before = record.stamp;
        m_held = m_outer->m_held + record.from;
    }
    s_turn = this;
}

UICanvas::Turn::~Turn()
{
    // The lines a window left waiting are its own and lie under what is drawn after it.
    if (CGameFont::Waiting())
        UI().RenderFont();

    const UIMark end = GEnv.UIRender->Mark();
    m_record.stamp = m_now;
    m_record.around = m_outer ? m_outer->m_now : 0;
    m_record.from = m_outer ? m_start - m_outer->m_start : UIMark{};
    m_record.size = end - m_start;
    m_record.cut = Cut();
    s_turn = m_outer;

    if (!m_window)
        return;
    m_window->GetAbsoluteRect(m_record.rect);
    if (m_again || m_unready != s_unready + CGameFont::Missed())
        m_window->Stale();
    if (s_names)
        s_names->push_back({m_start.command, end.command, m_window->WindowName(), m_window->GetDebugType()});
    if (s_counting)
    {
        const shared_str name = m_window->WindowName();
        const pcstr type = m_window->GetDebugType();
        const auto known = std::ranges::find_if(s_drawn, [&](const Drawn& drawn) { return drawn.type == type && drawn.name == name; });
        if (known != s_drawn.end())
            ++known->times;
        else
            s_drawn.push_back({name, type, 1});
    }
}

xr_vector<UICanvas::Drawn> UICanvas::TakeDrawn()
{
    s_counting = true;
    std::ranges::stable_sort(s_drawn, std::greater{}, &Drawn::times);
    return std::exchange(s_drawn, {});
}

UISurface& UISurface::operator=(UISurface&& other) noexcept
{
    std::swap(m_id, other.m_id);
    std::swap(m_record, other.m_record);
    std::swap(m_look, other.m_look);
    std::swap(m_window, other.m_window);
    return *this;
}

void UISurface::Drop()
{
    if (m_id && GEnv.UIRender)
        GEnv.UIRender->DropSurface(m_id);
    m_id = 0;
    m_record = {};
    m_window = nullptr;
}

bool UISurface::Stale(const CUIWindow& window) const
{
    return !m_id || m_window != &window || m_look != UICanvas::Look() || window.IsStale();
}

void UISurface::Draw(CUIWindow& window, bool from_nothing)
{
    const bool held = GEnv.UIRender->OpenSurface(m_id);
    if (!held || from_nothing || m_window != &window || m_look != UICanvas::Look())
        m_record = {};
    m_window = &window;
    m_look = UICanvas::Look();
    {
        UICanvas::Turn turn(nullptr, m_record);
        turn.m_before = m_record.stamp;
        window.Paint();
    }
    GEnv.UIRender->CloseSurface();
}

bool UISurface::Show(CUIWindow& window)
{
    UICanvas::Begin();
    if (!m_id)
        m_id = GEnv.UIRender->MakeSurface();

    if (!Stale(window) && GEnv.UIRender->ShowSurface(m_id))
    {
        if (g_ui_compare && !((Device.dwFrame + m_id) % kCompared))
            Compare(window);
        return false;
    }
    Draw(window, false);
    GEnv.UIRender->ShowSurface(m_id);
    return true;
}

void UISurface::Compare(CUIWindow& window)
{
    xr_vector<UICanvas::Named> names;
    UICanvas::s_names = &names;
    Draw(window, true);
    UICanvas::s_names = nullptr;

    const u32 at = GEnv.UIRender->SurfaceDiffers(m_id);
    if (at == u32(-1))
        return;
    // The innermost window stands before those it lies in.
    const auto named = std::ranges::find_if(names, [at](const UICanvas::Named& n) { return n.from <= at && at < n.to; });
    const bool found = named != names.end();
    Msg("! [ui] the window [%s] of [%s] changed without a word: %s, the command %u", found ? named->name.c_str() : "?",
        window.WindowName().c_str(), found ? named->type : "?", at);
}
