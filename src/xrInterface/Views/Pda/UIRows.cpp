// Copyright (c) 2026 Grizzly
// Released under the MIT licence, see License.txt

#include "pch.hpp"
#include "xrInterface/Views/Pda/UIRows.h"

#include "xrCore/Tuning.h"
#include "xrEngine/xr_input.h"
#include "xrInterface/Views/Kit/UIXmlInit.h"
#include "xrUICore/Cursor/UICursor.h"
#include "xrUICore/ui_focus.h"

namespace
{
struct PdaRowsData
{
    u32 double_click;
    float row_height, bar_width, bar_grip, thumb_least, step_most;
    void Read(const Tuning::Section& in)
    {
        in(double_click, "double_click");
        in(row_height, "row_height", 1.f);
        in(bar_width, "bar_width");
        in(bar_grip, "bar_grip");
        in(thumb_least, "thumb_least");
        in(step_most, "step_most");
    }
};
const Tuning::Table<PdaRowsData> g_pda_rows{"engine_pda_rows"};
} // namespace

CUIRow::CUIRow(const pcstr name) : CUIWindow(name) { UI().Focus().RegisterFocusable(this); }
CUIRow::~CUIRow() { UI().Focus().UnregisterFocusable(this); }

bool CUIRow::Hot() const { return CursorOverWindow() || UI().Focus().GetFocused() == this; }

void CUIRow::Show(const bool status)
{
    // Nobody looks for the cursor over what is hidden.
    if (!status && CursorOverWindow())
        OnFocusLost();
    inherited::Show(status);
}

u8 CUIRow::ShapeLook() const
{
    if (!IsEnabled())
        return SUIShapeSkin::Disabled;
    if (chosen)
        return Hot() ? SUIShapeSkin::Pushed : SUIShapeSkin::Checked;
    return Hot() ? SUIShapeSkin::Highlight : SUIShapeSkin::Normal;
}

bool CUIRow::OnMouseAction(const float x, const float y, const EUIMessages mouse_action)
{
    if (inherited::OnMouseAction(x, y, mouse_action))
        return true;
    if (mouse_action != WINDOW_LBUTTON_DOWN && mouse_action != WINDOW_LBUTTON_DB_CLICK)
        return false;
    // Two quick clicks at two rows are no double click of either.
    const u32 before = std::exchange(m_clicked, Device.dwTimeContinual);
    if (act_twice && before && m_clicked - before < g_pda_rows->double_click)
    {
        m_clicked = 0;
        act_twice();
    }
    else if (act)
        act();
    return true;
}

CUIRows::CUIRows()
    : CUIWindow("CUIRows"), m_pad(xr_new<CUIWindow>("Rows pad")), m_row_height(g_pda_rows->row_height),
      m_bar_width(g_pda_rows->bar_width)
{
    m_pad->SetAutoDelete(true);
    AttachChild(m_pad);
}

void CUIRows::InitRows(CUIXml& xml, const pcstr path)
{
    CUIXmlInit::InitWindow(xml, path, 0, this);
    m_columns = std::max(xml.ReadAttribInt(path, 0, "columns", 1), 1);
    m_gap = xml.ReadAttribFlt(path, 0, "gap", 0.f);
    m_row_height = std::max(xml.ReadAttribFlt(path, 0, "row_height", m_row_height), 1.f);
    m_bar_width = xml.ReadAttribFlt(path, 0, "bar_width", m_bar_width);
    m_margin = xml.ReadAttribFlt(path, 0, "margin", 0.f);
    const auto look = [&](const pcstr part, SUIShapeStyle& style) {
        string512 node;
        strconcat(node, path, ":", part);
        if (const auto skin = UIShape::ReadSkin(xml, node, 0))
            style = skin->looks[SUIShapeSkin::Normal];
    };
    look("track", m_track);
    look("thumb", m_thumb);
    m_pad->Place({}, GetWndSize());
}

void CUIRows::SetRows(Make make, Show show)
{
    m_make = std::move(make);
    m_show = std::move(show);
}

void CUIRows::Clear()
{
    for (const Seen& row : m_seen)
        m_pad->DetachChild(row.window);
    m_seen.clear();
    m_heights.clear();
    Measure();
}

void CUIRows::Fill(const int count)
{
    m_heights.resize(count, m_row_height);
    Measure();
    Arrange(true);
}

CUIWindow* CUIRows::Row(const int number) const
{
    const auto it = std::ranges::find(m_seen, number, &Seen::number);
    return number >= 0 && it != m_seen.end() ? it->window : nullptr;
}

int CUIRows::NumberOf(const CUIWindow* const row) const
{
    const auto it = std::ranges::find(m_seen, row, &Seen::window);
    return it != m_seen.end() ? it->number : -1;
}

int CUIRows::Hovered() const
{
    if (!CursorOverWindow())
        return -1;
    const auto it =
        std::ranges::find_if(m_seen, [](const Seen& row) { return row.number >= 0 && row.window->CursorOverWindow(); });
    return it != m_seen.end() ? it->number : -1;
}

float CUIRows::HeightOf(const int line) const
{
    const size_t from = size_t(line) * m_columns;
    const size_t to = std::min(from + m_columns, m_heights.size());
    float height = 0.f;
    for (size_t i = from; i < to; ++i)
        height = std::max(height, m_heights[i]);
    return height;
}

float CUIRows::Top(const int line) const
{
    float top = 0.f;
    for (int i = 0; i < line; ++i)
        top += HeightOf(i) + m_gap;
    return top;
}

void CUIRows::Measure()
{
    m_whole = Lines() ? Top(Lines()) - m_gap : 0.f;
    clamp(m_place, 0.f, std::max(m_whole - GetHeight(), 0.f));
}

void CUIRows::Arrange(const bool anew)
{
    if (anew)
        for (Seen& row : m_seen)
        {
            // What stood at its number before is shown in the same window: the focus stays in place.
            if (row.number >= Count())
            {
                row.number = -1;
                row.window->Show(false);
            }
            else if (row.number >= 0)
            {
                m_show(*row.window, row.number);
                m_heights[row.number] = row.window->GetHeight();
            }
        }

    // A row tells its height only when it is shown: once more when what was taken for granted was wrong.
    constexpr int passes = 8;
    for (int pass = 1; pass <= passes; ++pass)
    {
        Measure();
        int first = 0;
        float top = 0.f;
        while (first < Lines() && top + HeightOf(first) + m_gap <= m_place)
            top += HeightOf(first++) + m_gap;
        int last = first;
        for (float below = top; last < Lines() && below < m_place + GetHeight(); ++last)
            below += HeightOf(last) + m_gap;
        if (first > 0)
            top -= HeightOf(--first) + m_gap;
        last = std::min(last + 1, Lines());

        const int from = first * m_columns, to = std::min(last * m_columns, Count());
        for (Seen& row : m_seen)
            if (row.number >= 0 && (row.number < from || row.number >= to))
            {
                row.number = -1;
                row.window->Show(false);
            }

        bool right = true;
        for (int number = from; number < to; ++number)
        {
            if (Row(number))
                continue;
            auto it = std::ranges::find(m_seen, -1, &Seen::number);
            if (it == m_seen.end())
            {
                CUIWindow* const made = m_make();
                made->SetAutoDelete(true);
                m_pad->AttachChild(made);
                it = m_seen.insert(m_seen.end(), {made, -1});
            }
            it->number = number;
            it->window->Show(true);
            m_show(*it->window, number);
            const float height = it->window->GetHeight();
            if (fsimilar(height, m_heights[number], 0.01f))
                continue;
            // What is seen stays where it is when a row above it proves to be another.
            if (number / m_columns == first && first > 0)
                m_place = std::max(m_place + height - m_heights[number], 0.f);
            m_heights[number] = height;
            right = false;
        }
        if (!right && pass < passes)
            continue;

        for (int line = first; line < last; ++line)
        {
            for (int column = 0; column < m_columns; ++column)
                if (CUIWindow* const row = Row(line * m_columns + column))
                    row->SetWndPos({column * (row->GetWidth() + m_gap), top});
            top += HeightOf(line) + m_gap;
        }
        break;
    }
    m_pad->Place({0.f, -m_place}, {GetWidth(), std::max(m_whole, GetHeight())});
}

void CUIRows::ScrollTo(float place)
{
    clamp(place, 0.f, std::max(m_whole - GetHeight(), 0.f));
    if (fsimilar(place, m_place))
        return;
    m_place = place;
    Arrange(false);
}

void CUIRows::ScrollToRow(const int number)
{
    if (number < 0 || number >= Count())
        return;
    const int line = number / m_columns;
    const float top = Top(line), below = top + HeightOf(line);
    if (top < m_place)
        ScrollTo(top);
    else if (below > m_place + GetHeight())
        ScrollTo(below - GetHeight());
}

float CUIRows::Step() const { return std::min(m_row_height + m_gap, GetHeight() * g_pda_rows->step_most); }

void CUIRows::Reveal(const CUIWindow& inner)
{
    Frect own, its;
    GetAbsoluteRect(own);
    inner.GetAbsoluteRect(its);
    if (its.lt.y < own.lt.y || its.height() > own.height())
        ScrollBy(its.lt.y - own.lt.y);
    else if (its.rb.y > own.rb.y)
        ScrollBy(its.rb.y - own.rb.y);
}

bool CUIRows::OnMouseAction(const float x, const float y, const EUIMessages mouse_action)
{
    const float before = m_place;
    switch (mouse_action)
    {
    case WINDOW_LBUTTON_DOWN:
    case WINDOW_LBUTTON_DB_CLICK:
        m_by_bar = !Fits() && x >= GetWidth() - m_bar_width * g_pda_rows->bar_grip;
        if (m_by_bar)
            return true;
        break;
    case WINDOW_LBUTTON_UP: m_by_bar = false; break;
    case WINDOW_MOUSE_MOVE:
        if (!pInput->iGetAsyncKeyState(MOUSE_1))
            m_by_bar = false;
        else if (m_by_bar)
            ScrollTo(m_whole * y / GetHeight() - GetHeight() * 0.5f);
        else
            ScrollBy(-GetUICursor().GetCursorPositionDelta().y);
        break;
    case WINDOW_MOUSE_WHEEL_UP: ScrollBy(-Step()); break;
    case WINDOW_MOUSE_WHEEL_DOWN: ScrollBy(Step()); break;
    default: break;
    }
    if (!fsimilar(before, m_place) || m_by_bar)
        return true;
    return inherited::OnMouseAction(x, y, mouse_action);
}

bool CUIRows::ScrollAt(const Fvector2& /*at*/, const float by)
{
    if (Fits())
        return false;
    ScrollBy(by);
    return true;
}

void CUIRows::Draw()
{
    Frect rect;
    GetAbsoluteRect(rect);
    UI().PushScissor(rect);
    inherited::Draw();
    UI().PopScissor();

    if (Fits())
        return;
    const float kx = UI().ClientToScreenScaledY(1.f) / std::max(UI().ClientToScreenScaledX(1.f), 0.001f);
    const Frect bar = Frect().set(rect.rb.x - m_bar_width * kx, rect.lt.y, rect.rb.x, rect.rb.y);
    UIShape::Draw(bar, m_track);
    const float visible = GetHeight();
    const float top = rect.lt.y + visible * m_place / m_whole;
    const float length = std::max(visible * visible / m_whole, g_pda_rows->thumb_least);
    UIShape::Draw(Frect().set(bar.lt.x, top, bar.rb.x, std::min(top + length, rect.rb.y)), m_thumb);
}
