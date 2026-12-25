#pragma once
#include "xrUICore/Static/UIStatic.h"
#include "xrUICore/Static/UIStaticItem.h"

class CUISleepStatic final : public CUIStatic
{
private:
    using inherited = CUIStatic;

    int m_cur_time{};
    CUIStaticItem m_UIStaticItem2;

public:
    CUISleepStatic();
    void Draw() override;
    void Update() override;
    virtual void InitTextureEx(LPCSTR tex_name, LPCSTR sh_name = "hud" DELIMITER "default");
    pcstr GetDebugType() override { return "CUISleepStatic"; }

private:
    DECLARE_SCRIPT_REGISTER_FUNCTION(CUIStatic);
};
