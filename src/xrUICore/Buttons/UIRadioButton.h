#pragma once
#include "xrUICore/TabControl/UITabButton.h"

class CUIRadioButton final : public CUITabButton
{
    using inherited = CUITabButton;

public:
    void InitButton(Fvector2 pos, Fvector2 size) override;
    bool InitTexture(pcstr texture, bool fatal = true) override;
    void SendMessage(CUIWindow* pWnd, s16 msg, void* pData = nullptr) override;
    bool OnMouseDown(int mouse_btn) override;
    pcstr GetDebugType() override { return "CUIRadioButton"; }
};
