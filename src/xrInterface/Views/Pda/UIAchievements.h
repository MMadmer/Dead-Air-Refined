// Copyright (c) 2026 Grizzly
// Released under the MIT licence, see License.txt
#pragma once

#include "xrInterface/Views/Pda/UIRows.h"

namespace ui
{
struct FeatView;
}

// An achievement of the player: a picture, a name, what it gives.
class CUIAchievements final : public CUIRow
{
public:
    CUIAchievements() : CUIRow("CUIAchievements") {}

    void Init(CUIXml& xml, pcstr path);
    using CUIWindow::Show;
    void Show(const ui::FeatView& feat);
    // What the row itself has no place for.
    [[nodiscard]] const shared_str& Untold() const { return m_untold; }
    pcstr GetDebugType() override { return "CUIAchievements"; }

private:
    CUIStatic* m_icon{};
    CUIStatic* m_name{};
    CUIStatic* m_words{};
    CUIStatic* m_gives{};
    float m_height{};
    shared_str m_untold;
};
