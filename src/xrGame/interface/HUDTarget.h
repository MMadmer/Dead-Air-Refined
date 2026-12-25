#pragma once

#include "interface/HUDCrosshair.h"
#include "xrUICore/ui_defs.h"

class CHUDTarget
{
private:
    ui_shader hShader;
    float fuzzyShowInfo;

    bool m_bShowCrosshair;
    CHUDCrosshair HUDCrosshair;

public:
    CHUDTarget();
    ~CHUDTarget();
    void Render();
    void Load();
    CHUDCrosshair& GetHUDCrosshair() { return HUDCrosshair; }
    void ShowCrosshair(bool b);
};
