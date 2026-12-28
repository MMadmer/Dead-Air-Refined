#pragma once

#include "xrUICore/Windows/UIWindow.h"

class CUI3tButton;
class CUIXml;

// What the marks of the map mean: a sheet over the map with a row of up to four pictures and their words for each.
class UIMapLegend final : public CUIWindow
{
    using inherited = CUIWindow;

public:
    UIMapLegend() : CUIWindow("UIMapLegend") {}

    void init_from_xml(CUIXml& xml, pcstr path);

    void Show(bool status) override;
    void SendMessage(CUIWindow* pWnd, s16 msg, void* pData) override;

    pcstr GetDebugType() override { return "UIMapLegend"; }

private:
    CUI3tButton* m_close{};
};
