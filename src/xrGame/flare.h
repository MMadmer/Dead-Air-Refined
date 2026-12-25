#pragma once

#include "xrEngine/Feel_Touch.h"

class CSE_Abstract;

class CParticlesObject;

#include "hud_item_object.h"
#include "light_fixture.h"

class CFlare : public CHudItemObject
{
private:
    using inherited = CHudItemObject;
    enum FlareStates
    {
        eFlareHidden,
        eFlareShowing,
        eFlareIdle,
        eFlareHiding,
        eFlareDropping
    };

    LightFixture m_light;
    CParticlesObject* m_pFlareParticles;
    float m_work_time_sec;
    void SwitchOn();
    void SwitchOff();
    void FirePoint(Fvector&);
    Fmatrix LightPlace();
    void ParticlesMatrix(Fmatrix&);

public:
    void UpdateCL() override;
    void Load(LPCSTR section) override;
    bool net_Spawn(CSE_Abstract* DC) override;
    void net_Destroy() override;

    void OnStateSwitch(u32 S, u32 oldState) override;
    void OnAnimationEnd(u32 state) override;

    void UpdateXForm() override;

    void ActivateFlare();
    void DropFlare();
    bool IsFlareActive();
};
