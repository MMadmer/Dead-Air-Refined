#pragma once

#include "xrCore/Tuning.h"
#include "xrInterface/Model/Inventory.h"
#include "xrUICore/Windows/UIWindow.h"

class CUIStatic;
class CUIXml;
class CUIWeightLoad;
class UIHint;

// configs\engine\carried_weight.ltx: of the weight of a bag and of a deal.
struct CarriedWeight
{
    int digits, hint_delay;
    float gap, over_tint;
    float mark, mark_over;

    void Read(const Tuning::Section& in)
    {
        in(digits, "digits", 0);
        in(hint_delay, "hint_delay", 0);
        in(gap, "gap");
        in(over_tint, "over_tint", 0.f, 1.f);
        in(mark, "mark");
        in(mark_over, "mark_over");
    }
};
inline const Tuning::Table<CarriedWeight> g_carried_weight{"engine_carried_weight"};

// What somebody or something carries: its weight, and of the player its scale too.
class CUIWeightBar final : public CUIWindow
{
    CUIStatic* m_caption{};
    CUIStatic* m_weight{};
    CUIStatic* m_most{};
    // The player's load against the limits of his movement.
    CUIWeightLoad* m_load{};
    float m_end{}; // where the row of the numbers ends
    u32 m_weight_color{};

public:
    CUIWeightBar() : CUIWindow("CUIWeightBar") {}

    // The nodes <path>_weight, _weight_caption, _weight_max and _weight_bar, each optional. With a caption the numbers
    // go leftwards from the last one; without it each stands where its node is.
    void init_from_xml(CUIXml& uiXml, pcstr path);
    // the hint of the load bar
    void SetHintWnd(UIHint* hint);

    using CUIWindow::Show;
    void Show(const ui::LoadView& load);

    pcstr GetDebugType() override { return "CUIWeightBar"; }
};
