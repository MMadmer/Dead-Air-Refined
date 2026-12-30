// Copyright (c) 2026 Grizzly
// Released under the MIT licence, see License.txt
//
// What an upgrade is and does: its name, a few words, a sign with a comb for every property it changes, one tick a per
// cent, and why it cannot be installed when no picture says it. What does not fit scrolls.
#pragma once

#include "xrInterface/Model/Workshop.h"
#include "xrUICore/Windows/UIWindow.h"

class CUIShapeScrollView;
class CUIXml;

class CUIUpgradeCard final : public CUIWindow
{
    using inherited = CUIWindow;

public:
    CUIUpgradeCard() : CUIWindow("CUIUpgradeCard") {}

    void Init(CUIXml& xml, pcstr path);

    // None: the card is empty.
    void Show(const ui::UpgradeView* upgrade);
    using inherited::Show;

    // The wheel and the stick turn the text; false when all of it is in sight.
    bool Turn(int way);
    bool Read(float by);
    pcstr GetDebugType() override { return "CUIUpgradeCard"; }

private:
    void AddWords(pcstr node, const shared_str& words, float gap);
    void AddEffect(const ui::EffectView& effect);

    CUIXml* m_xml{};
    shared_str m_path;
    CUIShapeScrollView* m_rows{};
    float m_gap_name{}, m_gap_words{};
    std::optional<ui::UpgradeView> m_shown;
};
