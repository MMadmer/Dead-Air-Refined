// Copyright (c) 2026 Grizzly
// Released under the MIT licence, see License.txt
#include "StdAfx.h"

#include "object/light_fixture.h"

#include "object/LightingQuality.h"
#include "Include/xrRender/Kinematics.h"
#include "xrCDB/Frustum.h"
#include "xrCore/Tuning.h"
#include "xrEngine/xr_object.h"
#include "xrEngine/Accessibility.h"
#include "xrEngine/LightAnimLibrary.h"

namespace
{
// configs\engine\lighting_quality.ltx
struct FixtureQuality
{
    u32 bounces_from, in_the_air_from;

    void Read(const Tuning::Section& in)
    {
        in(bounces_from, "bounces_from");
        in(in_the_air_from, "in_the_air_from");
    }
};
const Tuning::Table<FixtureQuality> g_fixture_quality{"engine_lighting_quality"};

xr_vector<LightFixture*> burning_fixtures;
u32 applied_quality = u32(-1);

Fcolor share_of(Fcolor color, float share) { return color.mul_rgb(share); }

void stand(const LightFixture::Light& light, const Fmatrix& object, IKinematics* model, const Fvector& offset)
{
    Fmatrix at = object;
    if (model && light.bone != BI_NONE)
        at.mul_43(object, model->LL_GetTransform(light.bone));
    at.c.add(offset);
    light.render->set_rotation(at.k, at.i);
    light.render->set_position(at.c);
}
} // namespace

IRender_Light& LightFixture::create(IRender_Light::LT type)
{
    destroy();
    main.render = GEnv.Render->light_create();
    main.render->set_type(type);
    return *main.render;
}

IRender_Light& LightFixture::create(IRender_Light::LT type, pcstr section)
{
    IRender_Light& light = create(type);
    light.set_shadow(pSettings->read_if_exists<bool>(section, "light_shadow", true));
    light.set_volumetric(pSettings->r_bool(section, "light_volumetric"));
    set_range(pSettings->r_float(section, "light_range"));
    light.set_cone(pSettings->r_float(section, "light_angle"));
    if (pSettings->line_exist(section, "light_texture"))
        light.set_texture(pSettings->r_string(section, "light_texture"));

    const float brightness = pSettings->r_float(section, "light_brightness");
    if (const CLAItem* track = LALib.FindItem(pSettings->r_string(section, "light_color_animmator")))
        set_color(track, brightness);
    else
    {
        Fcolor color = pSettings->r_fcolor(section, "light_color");
        color.a = 1.f;
        set_color(color.mul_rgb(brightness));
    }
    return light;
}

IRender_Light& LightFixture::create_ambient(float share, float reach)
{
    ambient.render = GEnv.Render->light_create();
    ambient.render->set_type(IRender_Light::POINT);
    m_ambient_share = share;
    m_ambient_reach = reach;
    if (reach > 0.f)
        set_ambient_range(m_range * reach);
    return *ambient.render;
}

void LightFixture::destroy()
{
    burn(false);
    main = {};
    ambient = {};
    m_owner = nullptr;
    m_stand = {};
    m_offset = {};
    m_track = nullptr;
    m_color.set(1.f, 1.f, 1.f, 1.f);
    m_tint = m_color;
    m_brightness = m_main_share = m_ambient_share = 1.f;
    m_range = m_ambient_range = m_ambient_reach = 0.f;
    m_animated = m_bounce = m_volumetric = m_bulb = false;
}

void LightFixture::burn(bool on)
{
    if (on == m_on)
        return;
    m_on = on;
    if (on)
    {
        m_place = u32(burning_fixtures.size());
        burning_fixtures.push_back(this);
    }
    else
    {
        burning_fixtures[m_place] = burning_fixtures.back();
        burning_fixtures[m_place]->m_place = m_place;
        burning_fixtures.pop_back();
    }
}

void LightFixture::set_color(const Fcolor& color)
{
    m_track = nullptr;
    m_color = color;
    apply_color();
}

void LightFixture::set_color(const CLAItem* track, float brightness)
{
    m_track = track;
    m_brightness = brightness;
    apply_color();
}

void LightFixture::hold_color()
{
    set_color(own_color());
}

void LightFixture::set_tint(const Fcolor& tint)
{
    m_tint = tint;
    apply_color();
}

void LightFixture::set_range(float range)
{
    m_range = range;
    main.render->set_range(range);
    if (ambient.render && m_ambient_reach > 0.f)
        set_ambient_range(range * m_ambient_reach);
}

bool LightFixture::can_be_seen() const
{
    return m_range > 0.f && (m_track || m_color.r > 0.f || m_color.g > 0.f || m_color.b > 0.f);
}

void LightFixture::set_ambient_range(float range)
{
    m_ambient_range = range;
    ambient.render->set_range(range);
}

void LightFixture::set_bounce(float main_share)
{
    m_bounce = true;
    m_main_share = main_share;
    apply_color();
}

void LightFixture::set_volumetric(bool wanted)
{
    m_volumetric = wanted;
    main.render->set_volumetric(wanted && GameLighting::Quality() >= g_fixture_quality->in_the_air_from);
}

bool LightFixture::bounces() const { return m_bounce && GameLighting::Quality() >= g_fixture_quality->bounces_from; }

Fcolor LightFixture::own_color() const
{
    if (!m_track)
        return m_color;
    // A light that flickers or blinks is even for a player who has asked for calm ones.
    Fcolor color = share_of(g_accessibility.calm_lights ? m_track->Steady() : m_track->Calculate(Device.fTimeGlobal), m_brightness);
    color.a = 1.f;
    return color;
}

void LightFixture::apply_color()
{
    Fcolor color = own_color();
    color.r *= m_tint.r;
    color.g *= m_tint.g;
    color.b *= m_tint.b;
    main.render->set_color(share_of(color, bounces() ? m_main_share : 1.f));
    if (ambient.render)
        ambient.render->set_color(share_of(color, m_ambient_share));
}

void LightFixture::apply_quality()
{
    if (m_volumetric)
        main.render->set_volumetric(GameLighting::Quality() >= g_fixture_quality->in_the_air_from);
    if (ambient.render)
        ambient.render->set_active(m_on && (!m_bounce || bounces()));
    apply_color();
}

void LightFixture::follow(IGameObject& owner, bool animated)
{
    m_owner = &owner;
    m_stand = {};
    m_animated = animated;
}

void LightFixture::follow(const Stand& stand)
{
    m_owner = nullptr;
    m_stand = stand;
    m_animated = false;
}

void LightFixture::set_offset(const Fvector& offset)
{
    m_offset = offset;
    m_moved = true;
}

void LightFixture::set(bool on)
{
    if (!main.render)
        return;

    IKinematics* model = m_owner ? smart_cast<IKinematics*>(m_owner->Visual()) : nullptr;
    if (m_bulb && model && main.bone != BI_NONE)
    {
        model->LL_SetBoneVisible(main.bone, on, TRUE);
        if (on)
        {
            // A hidden bone stands nowhere until the bones are computed again.
            model->CalculateBones_Invalidate();
            model->CalculateBones(TRUE);
        }
    }

    burn(on);
    if (on && m_stand)
        place(m_stand(), nullptr);
    else if (on && m_owner)
        place(m_owner->XFORM(), model);
    main.render->set_active(on);
    apply_quality();
}

void LightFixture::place(const Fmatrix& object, IKinematics* model)
{
    m_object = object;
    m_moved = false;
    stand(main, object, model, m_offset);
    if (ambient.render)
        stand(ambient, object, model, m_offset);
}

// What the camera sees this frame, worked out when the first fixture asks.
class LightFixture::Picture
{
    CFrustum m_view;
    bool m_known{};

public:
    bool shows(const Fvector& center, float radius)
    {
        if (!std::exchange(m_known, true))
        {
            m_view.CreateFromMatrix(Device.mFullTransform, FRUSTUM_P_LRTB | FRUSTUM_P_FAR);
        }
        return m_view.testSphere_dirty(center, radius);
    }
};

void LightFixture::follow_owner(Picture& picture)
{
    if (m_stand)
        place(m_stand(), nullptr);
    if (!m_owner)
        return;
    // The bones of an owner whose light falls on nothing in the picture stay as they are.
    const bool pose_moves =
        m_animated && picture.shows(m_owner->Position(), _max(m_range, m_ambient_range) + m_owner->Radius());
    if (!pose_moves && !m_moved && !memcmp(&m_object, &m_owner->XFORM(), sizeof(m_object)))
        return;
    IKinematics* model = smart_cast<IKinematics*>(m_owner->Visual());
    if (model && (pose_moves || !m_animated))
        model->CalculateBones(TRUE);
    place(m_owner->XFORM(), model);
}

void LightFixture::update_all()
{
    const u32 quality = GameLighting::Quality();
    const bool changed = std::exchange(applied_quality, quality) != quality;
    Picture picture;
    for (LightFixture* fixture : burning_fixtures)
    {
        fixture->follow_owner(picture);
        if (changed)
            fixture->apply_quality();
        else if (fixture->m_track)
            fixture->apply_color();
    }
}
