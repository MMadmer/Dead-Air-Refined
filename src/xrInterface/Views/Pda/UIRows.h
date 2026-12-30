// Copyright (c) 2026 Grizzly
// Released under the MIT licence, see License.txt
//
// Long lists: only the rows in sight are windows, however many there are.
#pragma once

#include "xrUICore/Static/UIShape.h"
#include "xrUICore/Windows/UIWindow.h"

#include <algorithm>
#include <functional>

class CUIStatic;
class CUIXml;

// What can be chosen with the cursor or the gamepad: `highlight` of its shape under the cursor, `checked` while it is
// chosen, `pushed` when it is both.
class CUIRow : public CUIWindow
{
    using inherited = CUIWindow;

public:
    explicit CUIRow(pcstr name = "CUIRow");
    ~CUIRow() override;

    UIShown<bool> chosen{this};
    // A click, and a second one on the same row.
    std::function<void()> act, act_twice;

    [[nodiscard]] bool Hot() const;
    void Show(bool status) override;
    bool OnMouseAction(float x, float y, EUIMessages mouse_action) override;
    pcstr GetDebugType() override { return "CUIRow"; }

protected:
    u8 ShapeLook() const override;

private:
    u32 m_clicked{};
};

class CUIRows final : public CUIWindow
{
    using inherited = CUIWindow;

public:
    // Makes a row; the list keeps it.
    using Make = std::function<CUIWindow*()>;
    // Shows what stands at the number in a row, which takes the height it needs.
    using Show = std::function<void(CUIWindow&, int)>;

    CUIRows();

    // The window of `path` with columns, gap, row_height (of a row not seen yet), margin and bar_width;
    // <track shape=""/>, <thumb shape=""/>.
    void InitRows(CUIXml& xml, pcstr path);
    void SetRows(Make make, Show show);
    // Of the layout until it is said otherwise.
    void SetColumns(int columns) { m_columns = std::max(columns, 1); }
    void SetRowHeight(float height) { m_row_height = std::max(height, 1.f); }
    // The room for a row, without the bar.
    [[nodiscard]] float RowWidth() const { return (GetWidth() - m_margin + m_gap) / m_columns - m_gap; }

    // Drops the windows of the rows: the next ones are made another way.
    void Clear();
    // There are so many now, and each is shown anew. The place stays where it can.
    void Fill(int count);
    [[nodiscard]] int Count() const { return int(m_heights.size()); }
    // Null: out of sight.
    [[nodiscard]] CUIWindow* Row(int number) const;
    // -1: it is none of the list.
    [[nodiscard]] int NumberOf(const CUIWindow* row) const;
    // The number of the row under the cursor or in focus; -1: none.
    [[nodiscard]] int Hovered() const;

    void ScrollBy(float by) { ScrollTo(m_place + by); }
    bool ScrollAt(const Fvector2& at, float by) override;
    void ScrollTo(float place);
    void ScrollToBegin() { ScrollTo(0.f); }
    void ScrollToEnd() { ScrollTo(Whole()); }
    void ScrollToRow(int number);
    [[nodiscard]] bool Fits() const { return Whole() <= GetHeight() + 0.5f; }
    // One turn of the wheel.
    [[nodiscard]] float Step() const;

    bool Scrolls() const override { return true; }
    void Reveal(const CUIWindow& inner) override;
    bool OnMouseAction(float x, float y, EUIMessages mouse_action) override;
    void Draw() override;
    pcstr GetDebugType() override { return "CUIRows"; }

private:
    struct Seen
    {
        CUIWindow* window;
        int number; // -1: it waits
    };

    [[nodiscard]] int Lines() const { return (Count() + m_columns - 1) / m_columns; }
    [[nodiscard]] float HeightOf(int line) const;
    [[nodiscard]] float Top(int line) const;
    [[nodiscard]] float Whole() const { return m_whole; }
    // Rows for the numbers in sight and one line past each edge: a step of the gamepad leads there.
    void Arrange(bool anew);
    void Measure();

    CUIWindow* m_pad;
    Make m_make;
    Show m_show;
    xr_vector<Seen> m_seen;
    xr_vector<float> m_heights; // of the rows
    float m_place{}, m_whole{};
    float m_row_height{40.f}, m_gap{};
    int m_columns{1};
    bool m_by_bar{}; // the cursor holds the bar

    SUIShapeStyle m_track, m_thumb;
    float m_bar_width{5.f};
    float m_margin{}; // at the right of the rows, for the bar
};
