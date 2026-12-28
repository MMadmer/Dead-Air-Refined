#pragma once
#include "xrUICore/Windows/UIWindow.h"
#include "xrUICore/ProgressBar/UIProgressBar.h"

class CUIDoubleProgressBar final : public CUIWindow
{
public: // func
    CUIDoubleProgressBar();

    void InitFromXml(CUIXml& xml_doc, LPCSTR path);
    void SetTwoPos(float cur_value, float compare_value);
    // The colour of what both values reach; 0: the layout's own. Before SetTwoPos.
    void SetFillColor(u32 color);
    void SetBarWidth(float width);
    [[nodiscard]] float BarLeft() const { return m_progress_one.GetWndPos().x; }

    pcstr GetDebugType() override { return "CUIDoubleProgressBar"; }
    void FillDebugInfo() override;

protected:
    CUIProgressBar m_progress_one;
    CUIProgressBar m_progress_two;

    u32 m_less_color; // red
    u32 m_more_color; // green
    u32 m_own_color{0xFFFFFFFF};

}; // class CUIDoubleProgressBar
