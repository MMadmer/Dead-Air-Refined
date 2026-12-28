#pragma once

#include "xrInterface/Model/Inventory.h"
#include "xrUICore/Windows/UIWindow.h"

class CUIStatic;
class CUIXml;
class CUIWeightLoad;
class UIHint;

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
