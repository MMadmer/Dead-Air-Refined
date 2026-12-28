// Copyright (c) 2026 Grizzly
// Released under the MIT licence, see License.txt
#pragma once

#include "xrInterface/Model/ItemDetails.h"
#include "xrUICore/Windows/UIWindow.h"

class CUIDoubleProgressBar;
class CUIStatic;
class CUIXml;

// The colour of the theme for what is good or bad; `words` for a text, else for a scale.
u32 item_tone_color(ui::Tone tone, bool words);
// How wide the text of a static is in one line.
float item_text_width(CUIStatic& text);
// A text of the look of another one, in its place inside of `parent`.
CUIStatic* item_text_like(CUIStatic& look, CUIWindow& parent);

// The line that begins a block of a card: as wide as the block, the rows stand under it.
class CUIItemRule
{
public:
    // Reads <node>:<line> and the attribute rows_top, which says better where the rows begin.
    void Init(CUIXml& xml, pcstr node, pcstr line, CUIWindow& block);
    void Stretch(float width);
    [[nodiscard]] float Below() const { return m_below; }

private:
    CUIStatic* m_line{};
    float m_below{};
};

// The values of a thing as scales. A layout names a node after each row it has a place for; the others are not shown. With
// `columns` the rows flow in the order the thing gives them, `row_step` apart, and stretch with the window; without it each
// stands where the layout put it.
class CUIItemScales : public CUIWindow
{
    using inherited = CUIWindow;

public:
    using inherited::inherited;

    void ShowScales(std::span<const ui::ItemScale> scales);

    pcstr GetDebugType() override { return "CUIItemScales"; }

protected:
    struct SRow
    {
        shared_str name;
        CUIWindow* cell{};
        CUIStatic* sign{};
        CUIStatic* caption{};
        CUIStatic* value{};
        CUIDoubleProgressBar* bar{};
        float magnitude{100.f};
        pcstr unit{""};
        u32 color{}; // of the value
        bool stacked{}; // without columns: under the row before it
    };

    void ReadBlock(CUIXml& xml, pcstr node);
    // The cell of a row, as large as the block.
    SRow& AddRow(pcstr name);
    void ReadBar(CUIXml& xml, pcstr node, SRow& row);
    void ReadValue(CUIXml& xml, pcstr node, SRow& row, pcstr unit);
    // Under the rows that are shown.
    [[nodiscard]] float RowsBottom() const { return m_rows_bottom; }

private:
    CUIItemRule m_rule;
    xr_vector<SRow> m_rows;
    int m_columns{};
    float m_gap{}, m_step{}, m_height{}, m_rows_bottom{};
};
