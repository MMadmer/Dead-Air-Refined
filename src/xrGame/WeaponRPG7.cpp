#include "StdAfx.h"
#include "WeaponRPG7.h"
#include "xrServer_Objects_ALife_Items.h"
#include "ExplosiveRocket.h"
#include "Level.h"
#include "player_hud.h"

CWeaponRPG7::CWeaponRPG7() {}
CWeaponRPG7::~CWeaponRPG7() {}
void CWeaponRPG7::Load(LPCSTR section)
{
    inherited::Load(section);
    CRocketLauncher::Load(section);

    m_zoom_params.m_fScopeZoomFactor = pSettings->r_float(section, "max_zoom_factor");

    m_sRocketSection = pSettings->r_string(section, "rocket_class");
}

bool CWeaponRPG7::AllowBore() { return inherited::AllowBore() && 0 != iAmmoElapsed; }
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
    vis_hud = (!!iAmmoElapsed || GetState() == eReload);
    vis_weap = !!iAmmoElapsed;

    if (GetHUDmode())
    {
        HudItemData()->set_bone_visible("grenade", vis_hud, TRUE);
    }

    IKinematics* pWeaponVisual = smart_cast<IKinematics*>(Visual());
    VERIFY(pWeaponVisual);
    pWeaponVisual->LL_SetBoneVisible(pWeaponVisual->LL_BoneID("grenade"), vis_weap, TRUE);
}

bool CWeaponRPG7::net_Spawn(CSE_Abstract* DC)
{
    BOOL l_res = inherited::net_Spawn(DC);

    UpdateMissileVisibility();
    if (iAmmoElapsed && !getCurrentRocket())
        CRocketLauncher::SpawnRocket(m_sRocketSection, this);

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

    if (iAmmoElapsed && !getRocketCount())
        CRocketLauncher::SpawnRocket(m_sRocketSection.c_str(), this);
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

void CWeaponRPG7::OnEvent(NET_Packet& P, u16 type)
{
    inherited::OnEvent(P, type);
    u16 id;
    switch (type)
    {
    case GE_OWNERSHIP_TAKE:
    {
        P.r_u16(id);
        CRocketLauncher::AttachRocket(id, this);
    }
    break;
    case GE_OWNERSHIP_REJECT:
    case GE_LAUNCH_ROCKET:
    {
        bool bLaunch = (type == GE_LAUNCH_ROCKET);
        P.r_u16(id);
        CRocketLauncher::DetachRocket(id, bLaunch);
        if (bLaunch)
            UpdateMissileVisibility();
    }
    break;
    }
}
