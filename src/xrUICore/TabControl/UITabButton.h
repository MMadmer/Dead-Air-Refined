#pragma once
#include "xrUICore/Buttons/UI3tButton.h"

class CUITabButton : public CUI3tButton
{
    friend class CUIXmlInitBase;
    using inherited = CUI3tButton;

    bool m_btn_id_default_assigned{};

public:
    shared_str m_btn_id;

    CUITabButton();
    ~CUITabButton() override;

    void SendMessage(CUIWindow* pWnd, s16 msg, void* pData = nullptr) override;
    bool OnMouseAction(float x, float y, EUIMessages mouse_action) override;
    bool OnMouseDown(int mouse_btn) override;

    bool IsIdDefaultAssigned() const { return m_btn_id_default_assigned; }

    pcstr GetDebugType() override { return "CUITabButton"; }
};
