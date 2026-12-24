#ifndef CAR_LIGHTS_H
#define CAR_LIGHTS_H
#pragma once

#include "light_fixture.h"

class CCar;

// The headlights a vehicle's model declares in its user data: `[lights] headlights = <section>, ...`.
class CCarLights
{
public:
    // Reads the headlights anew.
    void Load(CCar& car);
    void SwitchHeadLights();
    void TurnOffHeadLights();
    LightFixture* FindLight(u16 bone);

private:
    xr_vector<xr_unique_ptr<LightFixture>> m_lights;
};

#endif
