#pragma once

#include "xrUICore/Static/UIStatic.h"

class CUIStatix final : public CUIStatic
{
public:
    CUIStatix();

    void Update() override;
    void OnFocusReceive() override;
    void OnFocusLost() override;
    bool OnMouseDown(int mouse_btn) override;
    void SetSelectedState(bool state);
    bool GetSelectedState();

    pcstr GetDebugType() override { return "CUIStatix"; }

private:
    void start_anim();
    void stop_anim();

    bool m_bSelected{};
};
