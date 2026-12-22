#pragma once

#include "CustomZone.h"
#include "Include/xrRender/KinematicsAnimated.h"
#include "ZoneVisual.h"

class CHairsZone : public CVisualZone
{
    using inherited = CVisualZone;

public:
    void Affect(SZoneObjectInfo* O) override;
    void Load(LPCSTR section) override;

protected:
    float m_min_speed_to_react;
    bool BlowoutState() override;
    void CheckForAwaking() override;

private:
    DECLARE_SCRIPT_REGISTER_FUNCTION(CGameObject);
};
