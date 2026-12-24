#pragma once

#include "HUDCrosshair.h"
#include "xrCDB/xr_collide_defs.h"
#include "xrEngine/ObjectRef.h"

class CHUDManager;

struct SPickParam
{
    collide::rq_result RQ;
    float power;
    u32 pass;
};

class CHUDTarget
{
private:
    ui_shader hShader;
    float fuzzyShowInfo;
    SPickParam PP;
    ObjectRef<IGameObject> m_pointed; // the object of PP.RQ

    bool m_bShowCrosshair;
    CHUDCrosshair HUDCrosshair;

private:
    collide::rq_results RQR;

public:
    CHUDTarget();
    ~CHUDTarget();
    void CursorOnFrame();
    void Render();
    void Load();
    // What the crosshair points at, without an object that is gone since the look.
    collide::rq_result GetRQ() const
    {
        collide::rq_result result = PP.RQ;
        result.O = m_pointed;
        return result;
    }
    float GetRQVis() { return PP.power; };
    CHUDCrosshair& GetHUDCrosshair() { return HUDCrosshair; }
    void ShowCrosshair(bool b);
};
