/*
Copyright (c) 2014 OpenXRay

Licensed under the Apache License, Version 2.0 (the "License");
you may not use this file except in compliance with the License.
You may obtain a copy of the License at

http://www.apache.org/licenses/LICENSE-2.0

Unless required by applicable law or agreed to in writing, software
distributed under the License is distributed on an "AS IS" BASIS,
WITHOUT WARRANTIES OR CONDITIONS OF ANY KIND, either express or implied.
See the License for the specific language governing permissions and
limitations under the License.
*/

#include "pch.hpp"

#include "ui_focus.h"
#include "Windows/UIWindow.h"
#include "Cursor/UICursor.h"

#include "xrEngine/editor_helper.h"

namespace
{
struct FocusCosts
{
    float row, touch, aside_cost, off_cost, overlap, list_reach;

    void Read(const Tuning::Section& in)
    {
        in(row, "row");
        in(touch, "touch");
        in(aside_cost, "aside_cost");
        in(off_cost, "off_cost");
        in(overlap, "overlap");
        in(list_reach, "list_reach");
    }
};
const Tuning::Table<FocusCosts> g_focus{"engine_window_focus"};

constexpr cpcstr short_direction(FocusDirection direction)
{
    switch (direction)
    {
    case FocusDirection::Same:       return "S";
    case FocusDirection::Up:         return "U";
    case FocusDirection::Down:       return "D";
    case FocusDirection::Left:       return "L";
    case FocusDirection::Right:      return "R";
    case FocusDirection::UpperLeft:  return "UL";
    case FocusDirection::UpperRight: return "UR";
    case FocusDirection::LowerLeft:  return "LL";
    case FocusDirection::LowerRight: return "LR";
    }
    XR_ASSUME(false);
    return "";
}

Fvector2 unit_vector(FocusDirection direction)
{
    constexpr float d = 0.7071068f;
    switch (direction)
    {
    case FocusDirection::Up:         return { 0.f, -1.f };
    case FocusDirection::Left:       return { -1.f, 0.f };
    case FocusDirection::Right:      return { 1.f, 0.f };
    case FocusDirection::UpperLeft:  return { -d, -d };
    case FocusDirection::UpperRight: return { d, -d };
    case FocusDirection::LowerLeft:  return { -d, d };
    case FocusDirection::LowerRight: return { d, d };
    default:                         return { 0.f, 1.f };
    }
}

FocusDirection get_focus_direction(const Fvector2& a, const Fvector2& b)
{
    if (a.similar(b, EPS_S))
        return FocusDirection::Same;

    Fvector2 delta;
    delta.sub(b, a);

    if (fis_zero(delta.y)) // same y
    {
        if (delta.x < 0)
            return FocusDirection::Left;

        return FocusDirection::Right;
    }
    if (delta.y < 0) // 'to' is above
    {
        if (fis_zero(delta.x)) // same x
            return FocusDirection::Up;
        if (delta.x < 0)
            return FocusDirection::UpperLeft;

        return FocusDirection::UpperRight;
    }

    // 'to' is below
    if (fis_zero(delta.x)) // same x
        return FocusDirection::Down;
    if (delta.x < 0)
        return FocusDirection::LowerLeft;

    return FocusDirection::LowerRight;
}

Fvector2 centre_of(const CUIWindow& window)
{
    Frect rect;
    window.GetAbsoluteRect(rect);
    return { (rect.lt.x + rect.rb.x) * 0.5f, (rect.lt.y + rect.rb.y) * 0.5f };
}

// What scrolls the window out of sight, if anything does.
const CUIWindow* hidden_by(const CUIWindow& window, const Fvector2& centre)
{
    for (const CUIWindow* over = window.GetParent(); over; over = over->GetParent())
    {
        if (!over->Scrolls())
            continue;
        Frect rect;
        over->GetAbsoluteRect(rect);
        if (!rect.in(centre.x, centre.y))
            return over;
    }
    return nullptr;
}

// The list that shows only a part of the window, or none, though it has room for the whole.
const CUIWindow* cut_by(const CUIWindow& window)
{
    Frect own, rect;
    window.GetAbsoluteRect(own);
    for (const CUIWindow* over = window.GetParent(); over; over = over->GetParent())
    {
        if (!over->Scrolls())
            continue;
        over->GetAbsoluteRect(rect);
        if (own.height() <= rect.height() && (own.lt.y < rect.lt.y - 0.5f || own.rb.y > rect.rb.y + 0.5f))
            return over;
    }
    return nullptr;
}

bool lies_in(const CUIWindow* window, const CUIWindow* outer)
{
    while (window && window != outer)
        window = window->GetParent();
    return window != nullptr;
}
} // namespace

void CUIFocusSystem::Focus(const CUIWindow* window)
{
    if (m_current_focused == window)
        return;
    if (m_current_focused)
        const_cast<CUIWindow*>(m_current_focused)->Stale();
    m_current_focused = window;
    if (window)
        const_cast<CUIWindow*>(window)->Stale();
}

void CUIFocusSystem::RegisterFocusable(const CUIWindow* focusable)
{
    if (!focusable || IsRegistered(focusable))
        return;

    m_non_valuable.emplace_back(focusable);
    m_arrangement = u32(-1);
}

void CUIFocusSystem::UnregisterFocusable(const CUIWindow* focusable)
{
    if (!focusable)
        return;

    if (m_current_focused == focusable)
        m_current_focused = nullptr;

    if (const auto it = std::find(m_valuable.begin(), m_valuable.end(), focusable);
        it != m_valuable.end())
    {
        m_valuable.erase(it);
    }

    if (const auto it = std::find(m_non_valuable.begin(), m_non_valuable.end(), focusable);
        it != m_non_valuable.end())
    {
        m_non_valuable.erase(it);
    }
}

bool CUIFocusSystem::IsRegistered(const CUIWindow* focusable) const
{
    return IsValuable(focusable) || IsNonValuable(focusable);
}

bool CUIFocusSystem::IsValuable(const CUIWindow* focusable) const
{
    if (!focusable)
        return false;
    const auto it = std::find(m_valuable.begin(), m_valuable.end(), focusable);
    return it != m_valuable.end();
}

bool CUIFocusSystem::IsNonValuable(const CUIWindow* focusable) const
{
    if (!focusable)
        return false;
    const auto it = std::find(m_non_valuable.begin(), m_non_valuable.end(), focusable);
    return it != m_non_valuable.end();

}

void CUIFocusSystem::Sort(const CUIWindow* root)
{
    // Those that change sides wait at the end of the other list, past the part this pass looks at.
    const auto old_valuable = m_valuable.size();
    for (auto it = m_non_valuable.begin(); it != m_non_valuable.end();)
    {
        const auto next = std::next(it);
        if ((*it)->IsFocusValuable(root, m_focus_locker))
            m_valuable.splice(m_valuable.end(), m_non_valuable, it);
        it = next;
    }

    auto it = m_valuable.begin();
    for (size_t i = 0; i < old_valuable; ++i)
    {
        const auto next = std::next(it);
        if (!(*it)->IsFocusValuable(root, m_focus_locker))
        {
            if (*it == m_current_focused)
                Focus(nullptr);
            m_non_valuable.splice(m_non_valuable.end(), m_valuable, it);
        }
        it = next;
    }
}

void CUIFocusSystem::Update(const CUIWindow* root)
{
    if (const u32 arrangement = CUIWindow::Arrangement(); arrangement != m_arrangement || root != m_root || m_focus_locker != m_sorted_locker)
    {
        Sort(root);
        m_arrangement = arrangement;
        m_root = root;
        m_sorted_locker = m_focus_locker;
    }

    if (!m_current_focused || m_current_focused->CursorOverWindow())
        return;
    if (Stepping())
    {
        // A row scrolled away gives the focus to the one that came in its place; anything else that moved keeps it. The list
        // stays as it was scrolled.
        const CUIWindow* const list = cut_by(*m_current_focused);
        if (const CUIWindow* const to = list ? Nearest(UI().GetUICursor().GetCursorPosition(), list) : m_current_focused)
            Stand(to);
    }
    else
        Focus(nullptr);
}

bool CUIFocusSystem::Stepping() const
{
    return m_current_focused && Parked();
}

bool CUIFocusSystem::Parked() const { return UI().GetUICursor().GetCursorPosition().similar(m_stepped, 0.01f); }

const CUIWindow* CUIFocusSystem::Hovered() const
{
    const auto it = std::find_if(m_valuable.begin(), m_valuable.end(), [](const CUIWindow* w) { return w->CursorOverWindow(); });
    return it != m_valuable.end() ? *it : nullptr;
}

void CUIFocusSystem::SetFocused(const CUIWindow* window)
{
    for (CUIWindow* over = window ? window->GetParent() : nullptr; over; over = over->GetParent())
    {
        if (over->Scrolls())
            over->Reveal(*window);
    }
    Stand(window);
}

void CUIFocusSystem::Stand(const CUIWindow* window)
{
    Focus(window);
    UI().GetUICursor().WarpToWindow(window);
    m_stepped = UI().GetUICursor().GetCursorPosition();
}

CUIWindow* CUIFocusSystem::First(const CUIWindow* within) const
{
    const float row = g_focus->row;
    const CUIWindow* first{};
    Fvector2 at{};
    for (const CUIWindow* window : m_valuable)
    {
        const Fvector2 centre = centre_of(*window);
        if ((within && !lies_in(window, within)) || hidden_by(*window, centre) || !Frect().set(0.f, 0.f, UI_BASE_WIDTH, UI_BASE_HEIGHT).in(centre.x, centre.y))
            continue;
        if (first && (centre.y > at.y + row || (centre.y > at.y - row && centre.x >= at.x)))
            continue;
        first = window;
        at = centre;
    }
    return const_cast<CUIWindow*>(first);
}

CUIWindow* CUIFocusSystem::Nearest(const Fvector2& from, const CUIWindow* within) const
{
    const CUIWindow* nearest{};
    float least = type_max<float>;
    for (const CUIWindow* window : m_valuable)
    {
        const Fvector2 centre = centre_of(*window);
        const float away = centre.distance_to(from);
        if (away >= least || (within && (!lies_in(window, within) || cut_by(*window))) || hidden_by(*window, centre))
            continue;
        nearest = window;
        least = away;
    }
    return const_cast<CUIWindow*>(nearest);
}

// The first is what lies ahead, the second, for want of one, is anything on that side. Things are measured from edge to
// edge, so a wide or a high one is not passed over; what the straight way crosses is not aside, and to a side counts
// more. In a list a step up or down goes to the nearest row, a step across stays in the row.
std::pair<CUIWindow*, CUIWindow*> CUIFocusSystem::FindClosestIn(const CUIWindow* within, const Fvector2& from,
    FocusDirection direction) const
{
    const FocusCosts& costs = *g_focus;
    const Fvector2 way = unit_vector(direction);
    const bool level = fis_zero(way.y), upright = fis_zero(way.x);

    // What the step is made from; a bare point when nothing stands there.
    const auto stands = [&from](const CUIWindow* window) { return window && centre_of(*window).similar(from, 1.f); };
    const CUIWindow* own = stands(m_current_focused) ? m_current_focused : nullptr;
    if (!own)
    {
        const auto it = std::ranges::find_if(m_valuable, stands);
        own = it != m_valuable.end() ? *it : nullptr;
    }
    const Frect here = own ? own->AbsoluteRect() : Frect().set(from, from);
    const CUIWindow* list = own ? own->GetParent() : nullptr;
    while (list && !list->HasRows())
        list = list->GetParent();

    // The two edges of a thing along the way, the nearer first, and its two sides.
    const auto edges = [&](const Frect& r) -> std::pair<float, float>
    {
        if (level)
            return way.x > 0.f ? std::pair{ r.lt.x, r.rb.x } : std::pair{ -r.rb.x, -r.lt.x };
        return way.y > 0.f ? std::pair{ r.lt.y, r.rb.y } : std::pair{ -r.rb.y, -r.lt.y };
    };
    const auto sides = [&](const Frect& r) { return level ? std::pair{ r.lt.y, r.rb.y } : std::pair{ r.lt.x, r.rb.x }; };

    struct Best
    {
        const CUIWindow* window{};
        float cost{ type_max<float> };
        void Take(const CUIWindow* other, float its_cost)
        {
            if (its_cost < cost)
                *this = { other, its_cost };
        }
    } ahead, aside, in_row;
    struct Row
    {
        const CUIWindow* window;
        float gap, across, reach;
    };
    xr_vector<Row> rows;

    for (const CUIWindow* window : m_valuable)
    {
        if (window == own || window == m_current_focused || (within && !lies_in(window, within)))
            continue;

        const Frect rect = window->AbsoluteRect();
        const Fvector2 centre = centre_of(*window);
        // A row that is scrolled out of sight is a step away only for one in the same list.
        if (const CUIWindow* scroller = hidden_by(*window, centre); scroller && !lies_in(own ? own : m_current_focused, scroller))
            continue;
        const Fvector2 delta = { centre.x - from.x, centre.y - from.y };
        const float along = delta.dotproduct(way);
        if (along < 1.f)
            continue;
        const float off = _abs(delta.x * way.y - delta.y * way.x);
        if (!level && !upright)
        {
            (off <= along ? ahead : aside).Take(window, along + off * costs.aside_cost);
            continue;
        }

        const auto [near_edge, far_edge] = edges(rect);
        const auto [own_near, own_far] = edges(here);
        const float gap = near_edge - own_far, reach = _min(far_edge - near_edge, own ? own_far - own_near : type_max<float>);
        const bool beyond = gap > reach * -costs.overlap;
        const auto [first, last] = sides(rect);
        const auto [own_first, own_last] = sides(here);
        const float between = _max(first - own_last, own_first - last);
        const float across = between < (own ? -costs.touch : EPS) ? 0.f : _max(between, 0.f) + costs.touch;

        if (list && beyond && lies_in(window, list))
        {
            if (upright)
                rows.push_back({ window, gap, across + off * costs.off_cost, reach });
            else if (!across)
                in_row.Take(window, gap + off * costs.off_cost);
            continue;
        }
        (beyond && across <= along ? ahead : aside).Take(window, _max(gap, 0.f) + across * costs.aside_cost + off * costs.off_cost);
    }

    if (!rows.empty())
    {
        const Row& nearest = *std::ranges::min_element(rows, {}, &Row::gap);
        const float far_gap = nearest.gap + nearest.reach * costs.list_reach;
        for (const Row& row : rows)
            if (row.gap <= far_gap)
                in_row.Take(row.window, row.across);
    }

    // We hold const pointers to guarantee that we don't do anything.
    // But the caller can do anything.
    return { const_cast<CUIWindow*>(in_row.window ? in_row.window : ahead.window), const_cast<CUIWindow*>(aside.window) };
}

bool CUIFocusSystem::FillDebugTree(const CUIDebugState& debugState)
{
    ImGuiTreeNodeFlags flags = ImGuiTreeNodeFlags_OpenOnDoubleClick | ImGuiTreeNodeFlags_OpenOnArrow;
    if (debugState.selected == this)
        flags |= ImGuiTreeNodeFlags_Selected;

    const bool open = ImGui::TreeNodeEx(this, flags, "Focus system (%s)", GetDebugType());
    if (ImGui::IsItemClicked())
        debugState.select(this);

    if (open)
    {
        if (m_valuable.empty())
            ImGui::BulletText("Valuable: 0");
        else
        {
            if (ImGui::TreeNode(&m_valuable, "Valuable: %zu", m_valuable.size()))
            {
                const auto prevExamined = debugState.examined;
                // Make sure we only draw debug data only in the focus system tree structure
                debugState.examined = nullptr;

                for (const auto& window : m_valuable)
                {
                    const_cast<CUIWindow*>(window)->FillDebugTree(debugState);
                }

                if (CUIWindow* examinedWindow = smart_cast<CUIWindow*>(debugState.examined))
                {
                    const auto& colors = debugState.settings.colors;
                    for (const auto& window : m_valuable)
                    {
                        if (window == examinedWindow)
                            continue;
                        DrawDebugInfo(*examinedWindow, *window, colors.directionArrow, colors.directionText);
                    }
                }

                debugState.examined = prevExamined;
                ImGui::TreePop();
            }
        }

        if (m_non_valuable.empty())
            ImGui::BulletText("Non valuable: 0");
        else
        {
            if (ImGui::TreeNode(&m_non_valuable, "Non valuable: %zu", m_non_valuable.size()))
            {
                for (auto& window : m_non_valuable)
                    const_cast<CUIWindow*>(window)->FillDebugTree(debugState);
                ImGui::TreePop();
            }
        }

        ImGui::TreePop();
    }

    return open;
}
void CUIFocusSystem::FillDebugInfo()
{
    if (!ImGui::CollapsingHeader(CUIFocusSystem::GetDebugType()))
        return;

    ImGui::LabelText("Current focused", "%s", m_current_focused ? m_current_focused->WindowName().c_str() : "none");
    ImGui::LabelText("Locker", "%s", m_focus_locker ? m_focus_locker->WindowName().c_str() : "none");
}

void CUIFocusSystem::DrawDebugInfo(const CUIWindow& from, const CUIWindow& to, u32 color, u32 textColor) const
{
    const auto mainVP = ImGui::GetMainViewport();
    const auto draw_list = ImGui::GetForegroundDrawList(mainVP);

    auto fromPos = from.GetAbsoluteCenterPos();
    auto toPos = to.GetAbsoluteCenterPos();

    UI().ClientToScreenScaled(fromPos);
    UI().ClientToScreenScaled(toPos);

    const auto direction = get_focus_direction(fromPos, toPos);
    const auto text = short_direction(direction);
    ImVec2 text_size = ImGui::CalcTextSize(text);

    Fcolor clr = color;
    const float radius = text_size.x > text_size.y ? text_size.x / 1.5f : text_size.y / 1.5f;

    draw_list->AddLine((ImVec2&)fromPos, (ImVec2&)toPos, clr.get_windows(), 2.0f);
    draw_list->AddCircleFilled((ImVec2&)toPos, radius, clr.get_windows());

    clr = textColor;
    text_size /= 2;
    toPos.sub((Fvector2&)text_size);
    draw_list->AddText((ImVec2&)toPos, clr.get_windows(), text);
}
