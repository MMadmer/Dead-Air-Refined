#pragma once

#include "HUDCrosshair.h"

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
