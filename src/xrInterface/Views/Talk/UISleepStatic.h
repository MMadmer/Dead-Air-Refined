// Copyright (c) 2026 Grizzly
// Released under the MIT licence, see License.txt
#pragma once
#include "xrUICore/Static/UIStatic.h"
#include "xrUICore/Static/UIStaticItem.h"

// Seven hours of the sky's picture, from the last hour of the sleep the player has set (ui::sleep()). The picture holds
// a whole day, 85 pixels to the hour, and goes on from its beginning.
class CUISleepStatic final : public CUIStatic
{
private:
    using inherited = CUIStatic;

    CUIStaticItem m_UIStaticItem2;
    u32 m_hour{u32(-1)};
    float m_rest{}; // the pixels that are taken from the beginning of the picture

public:
    CUISleepStatic();
    void Draw() override;
    void Update() override;
    virtual void InitTextureEx(LPCSTR tex_name, LPCSTR sh_name = "hud" DELIMITER "default");
    pcstr GetDebugType() override { return "CUISleepStatic"; }

private:
    DECLARE_SCRIPT_REGISTER_FUNCTION(CUIStatic);
};
