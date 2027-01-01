// Copyright (c) 2026 Grizzly
// Released under the MIT licence, see License.txt

#include "StdAfx.h"
#include "object/seats/Turrets.h"

#include "object/GameObject.h"
#include "Include/xrRender/Kinematics.h"
#include "object/seats/TurretDef.h"
#include "object/ShootingObject.h"
#include "base/weapon_def.h"
#include "xrCore/Tuning.h"

namespace
{
struct NobodyAtGun
{
    float fires_within; // degrees

    void Read(const Tuning::Section& in) { in(fires_within, "fires_within"); }
};
const Tuning::Table<NobodyAtGun> g_nobody_at_gun{"engine_gunners_nobody"};
constexpr pcstr of_the_model = "mounted_weapon_definition";
} // namespace

TurretGun::TurretGun(CGameObject& object, const TurretDef& def, const shared_str& section) : m_section(section)
{
    m_mount.attach(object, def.bones, def.slew);
    m_mount.hold();
    LoadGun(def.gun.c_str(), m_mount);
    if (m_gun_def->flashes)
        Light_Create();
    m_drops_shells = false;
}

void TurretGun::work(const bool on)
{
    if (!on)
    {
        FireEnd();
        StopLight();
        m_trigger = false;
    }
    if (on == m_works)
        return;
    m_works = on;
    // An object at rest is not asked every frame, and neither is one nobody is near to.
    CGameObject& object = m_mount.platform();
    if (on)
    {
        object.processing_activate();
        object.MakeMeCrow();
    }
    else
        object.processing_deactivate();
}

void TurretGun::obey(const u16 order, const bool on)
{
    switch (order)
    {
    case Work: work(on); break;
    case Fire: on ? FireStart() : FireEnd(); break;
    case FireItself: m_fires_itself = on; break;
    case Ahead: m_mount.look_ahead(); break;
    }
}

void TurretGun::take(const u16 gunner)
{
    m_mount.answers(gunner);
    work(true);
}

void TurretGun::leave()
{
    work(false);
    m_mount.answers(m_mount.platform().ID());
}

void TurretGun::operate(const Fvector& way, const bool trigger)
{
    look_along(way);
    if (trigger == m_trigger)
        return;
    m_trigger = trigger;
    trigger ? FireStart() : FireEnd();
}

void TurretGun::frame()
{
    if (!m_works)
        return;
    m_mount.platform().MakeMeCrow();

    m_mount.update(Device.fTimeDelta);
    m_on_target = m_mount.turret().on_target(g_nobody_at_gun->fires_within * PI / 180.f);
    if (m_fires_itself)
        m_on_target ? FireStart() : FireEnd();
    UpdateGun(Device.fTimeDelta, IsWorking());
    RenderLight();
}

void TurretGun::put_down()
{
    work(false);
    m_mount.let_go();
}

namespace Parts
{
void Turrets::add(const CInifile& config, const pcstr section, IKinematics& model)
{
    if (const std::optional<TurretDef> def = TurretDef::read(config, section, model))
        m_guns.push_back(xr_make_unique<TurretGun>(object(), *def, section));
    else
        Msg("! [%s] turrets: [%s] is left out", object().cNameSect().c_str(), section);
}

void Turrets::spawned()
{
    if (m_read)
        return;
    m_read = true;
    m_guns.clear();

    const pcstr own = object().cNameSect().c_str();
    IKinematics* const model = PKinematics(object().Visual());
    if (!model)
        return;
    if (!pSettings->line_exist(own, "turrets"))
    {
        if (const CInifile* const said = model->LL_UserData(); said && said->section_exist(of_the_model))
            add(*said, of_the_model, *model);
        return;
    }

    const pcstr list = pSettings->r_string(own, "turrets");
    string128 name;
    for (int i = 0, count = _GetItemCount(list); i < count; ++i)
        add(*pSettings, _GetItem(list, i, name), *model);
}

// (The seats let go of them when they leave, before these or after: they are there until the next time.)
void Turrets::leaving()
{
    for (const auto& gun : m_guns)
        gun->put_down();
    m_read = false;
}

void Turrets::frame()
{
    for (const auto& gun : m_guns)
        gun->frame();
}
} // namespace Parts
