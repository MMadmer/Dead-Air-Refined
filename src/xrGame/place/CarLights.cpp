#include "StdAfx.h"
#include "place/CarLights.h"
#include "place/Car.h"
#include "Include/xrRender/Kinematics.h"
#include "object/GameObject.h"
#include "object/light_fixture.h"

void CCarLights::Load(CCar& car)
{
    m_lights.clear();
    auto* model = smart_cast<IKinematics*>(car.Visual());
    const CInifile* const ini = car.of_model("lights");
    if (!ini)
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

bool CCarLights::burn() const { return std::ranges::any_of(m_lights, &LightFixture::burns); }

float CCarLights::reach() const
{
    float farthest = 0.f;
    for (const auto& light : m_lights)
        farthest = std::max(farthest, light->range());
    return farthest;
}

void CCarLights::SwitchHeadLights()
{
    const bool burn_now = burn();
    for (const auto& light : m_lights)
        light->set(!burn_now);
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
