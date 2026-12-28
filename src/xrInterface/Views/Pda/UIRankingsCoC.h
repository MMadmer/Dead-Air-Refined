// Copyright (c) 2026 Grizzly
// Released under the MIT licence, see License.txt
#pragma once

#include "xrInterface/Views/Pda/UIPdaPage.h"
#include "xrInterface/Views/Pda/UIRows.h"

namespace ui
{
struct RankCard;
struct RankView;
} // namespace ui

// A row of the rating.
class CUIRankingsCoC final : public CUIRow
{
public:
    CUIRankingsCoC() : CUIRow("CUIRankingsCoC") {}

    void Init(CUIXml& xml, pcstr path);
    using CUIWindow::Show;
    void Show(const ui::RankView& rank);
    [[nodiscard]] const shared_str& Hint() const { return m_hint; }
    pcstr GetDebugType() override { return "CUIRankingsCoC"; }

private:
    SPersonParts m_person;
    CUIStatic* m_place{};
    CUIStatic* m_points{};
    // In the words of the scripts.
    CUIStatic* m_icon{};
    CUIStatic* m_words{};
    float m_height{};
    shared_str m_hint;
};

// What is known of somebody of the rating: a sheet beside his row.
class CUIRankCard final : public CUIWindow
{
public:
    CUIRankCard() : CUIWindow("CUIRankCard") {}

    void Init(CUIXml& xml, pcstr path);
    void Tell(const ui::RankCard& card, const CUIWindow& row);
    pcstr GetDebugType() override { return "CUIRankCard"; }

private:
    SPersonParts m_person;
    CUIStatic* m_level{};
    CUIShape* m_pin{};
    CUIStatic* m_seen{};
    CUIStatic* m_stalkers{};
    CUIStatic* m_mutants{};
    CUIStatic* m_artefacts{};
    CUIStatic* m_sold{};
};
