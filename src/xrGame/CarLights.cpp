#include "StdAfx.h"
#include "CarLights.h"
#include "Car.h"
#include "Include/xrRender/Kinematics.h"

void CCarLights::Load(CCar& car)
{
    m_lights.clear();
    auto* model = smart_cast<IKinematics*>(car.Visual());
    const CInifile* ini = model->LL_UserData();
    if (!ini->section_exist("lights"))
        return;

    pcstr headlights = ini->r_string("lights", "headlights");
    const int count = _GetItemCount(headlights);
    for (int i = 0; i < count; ++i)
    {
        string64 section;
        _GetItem(headlights, i, section);

        LightFixture& fixture = *m_lights.emplace_back(xr_make_unique<LightFixture>());
        IRender_Light& light = fixture.create(IRender_Light::SPOT);
        light.set_shadow(true);
        fixture.set_range(ini->r_float(section, "range"));
        light.set_cone(deg2rad(ini->r_float(section, "cone_angle")));
        light.set_texture(ini->r_string(section, "spot_texture"));
        fixture.set_color(ini->r_fcolor(section, "color"));
        fixture.main.bone = model->LL_BoneID(ini->r_string(section, "bone"));
        fixture.set_bulb();
        fixture.follow(car, true);
        fixture.set(false);
    }
}

void CCarLights::SwitchHeadLights()
{
    for (const auto& light : m_lights)
        light->set(!light->burns());
}

void CCarLights::TurnOffHeadLights()
{
    for (const auto& light : m_lights)
        light->set(false);
}

LightFixture* CCarLights::FindLight(u16 bone)
{
    const auto found = std::ranges::find_if(m_lights, [bone](const auto& light) { return light->main.bone == bone; });
    return found != m_lights.end() ? found->get() : nullptr;
}
