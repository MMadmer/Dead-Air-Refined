#include "StdAfx.h"
#include "item/WeaponRPG7.h"
#include "item/player_hud.h"
#include "base/combat/WeaponCore.h"
#include "base/combat/WeaponMount.h"
#include "item/da_hud_obstacle.h"
#include "base/game_event.h"
#include "object/GameObject.h"
#include "item/HudItem.h"
#include "base/section_defs.h"
#include "object/ShootingObject.h"
#include "item/Weapon.h"
#include "base/weapon_def.h"
#include "base/alife_space.h"
#include "base/xrMessages.h"
#include "alife/xrServer_Object_Base.h"

CWeaponRPG7::CWeaponRPG7() {}
CWeaponRPG7::~CWeaponRPG7() {}
CWeaponRPG7::Def::Def(const CInifile& ini, const shared_str& section)
    : rocket(ini.r_string(section, "rocket_class")), zoom(ini.r_float(section, "max_zoom_factor"))
{
}

void CWeaponRPG7::Load(LPCSTR section)
{
    m_rocket_def = &def_of<Def>(section);
    CRocketLauncher::Load(section);
    inherited::Load(section);
}

float CWeaponRPG7::ScopeZoom(const ScopeDef& scope) const
{
    return m_weapon_def->fit.scope == ALife::eAddonPermanent ? m_rocket_def->zoom : inherited::ScopeZoom(scope);
}

bool CWeaponRPG7::AllowBore() { return inherited::AllowBore() && 0 != GetAmmoElapsed(); }
void CWeaponRPG7::FireTrace(const combat::Line& line)
{
    inherited::FireTrace(line);
    UpdateMissileVisibility();
}

void CWeaponRPG7::on_a_hud_attach()
{
    inherited::on_a_hud_attach();
    UpdateMissileVisibility();
}

void CWeaponRPG7::UpdateMissileVisibility()
{
    bool vis_hud, vis_weap;
    vis_hud = (!!GetAmmoElapsed() || GetState() == eReload);
    vis_weap = !!GetAmmoElapsed();

    if (GetHUDmode())
    {
        HudItemData()->set_bone_visible(g_weapon_bones->grenade, vis_hud, TRUE);
    }

    IKinematics* pWeaponVisual = smart_cast<IKinematics*>(Visual());
    VERIFY(pWeaponVisual);
    pWeaponVisual->LL_SetBoneVisible(pWeaponVisual->LL_BoneID(g_weapon_bones->grenade), vis_weap, TRUE);
}

bool CWeaponRPG7::net_Spawn(CSE_Abstract* DC)
{
    BOOL l_res = inherited::net_Spawn(DC);

    UpdateMissileVisibility();
    if (GetAmmoElapsed() && !getCurrentRocket())
        CRocketLauncher::SpawnRocket(m_rocket_def->rocket, this);

    return l_res;
}

void CWeaponRPG7::OnStateSwitch(u32 S, u32 oldState)
{
    inherited::OnStateSwitch(S, oldState);
    UpdateMissileVisibility();
}

void CWeaponRPG7::UnloadMagazine(bool spawn_ammo)
{
    inherited::UnloadMagazine(spawn_ammo);
    UpdateMissileVisibility();
}

void CWeaponRPG7::ReloadMagazine()
{
    inherited::ReloadMagazine();

    if (GetAmmoElapsed() && !getRocketCount())
        CRocketLauncher::SpawnRocket(m_rocket_def->rocket, this);
}

void CWeaponRPG7::SwitchState(u32 S) { inherited::SwitchState(S); }
void CWeaponRPG7::FireStart() { inherited::FireStart(); }
void CWeaponRPG7::switch2_Fire()
{
    m_iShotNum = 0;
    m_bFireSingleShot = true;
    m_core.release();

    if (GetState() == eFire && getRocketCount())
    {
        combat::Line line = LineOfFire();
        if (IsHudModeNow())
        {
            line.position = get_LastFP();
            // the rocket leaves from where the launcher is held, not from where a wall has turned it
            if (const attachable_hud_item* hud_item = HudItemData())
                hud_item->m_obstacle.undo(line.position);
        }
        LaunchRocket(*this, line, H_Parent()->ID());
    }
}

void CWeaponRPG7::PlayAnimReload()
{
    VERIFY(GetState() == eReload);
    PlayHUDMotion("anm_reload", "anim_reload", FALSE, this, GetState());
}

void CWeaponRPG7::OnEvent(const GameEvent& event)
{
    inherited::OnEvent(event);
    switch (event.type)
    {
    case GE_OWNERSHIP_TAKE: CRocketLauncher::AttachRocket(event.as<GameEvent::Object>().id, this); break;
    case GE_OWNERSHIP_REJECT:
    case GE_LAUNCH_ROCKET:
    {
        bool bLaunch = (event.type == GE_LAUNCH_ROCKET);
        CRocketLauncher::DetachRocket(event.as<GameEvent::Release>().item, bLaunch);
        if (bLaunch)
            UpdateMissileVisibility();
    }
    break;
    }
}
