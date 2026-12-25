#include "StdAfx.h"
#include "WeaponRG6.h"
#include "ammo_def.h"
#include "Cartridge.h"
#include "combat/Damage.h"
#include "combat/WeaponMount.h"
#include "game_event.h"
#include "GameObject.h"
#include "HudItem.h"
#include "section_defs.h"
#include "Weapon.h"
#include "WeaponMagazined.h"
#include "WeaponShellLoaded.h"
#include "xrServerEntities/xrMessages.h"
#include "xrServerEntities/xrServer_Object_Base.h"
#include "xrServices/BugReportService.h"

CWeaponRG6::~CWeaponRG6() {}
bool CWeaponRG6::net_Spawn(CSE_Abstract* DC)
{
    bool l_res = inheritedSG::net_Spawn(DC);
    if (!l_res)
        return l_res;

    if (iAmmoElapsed && !getCurrentRocket())
    {
        for (const CCartridge& round : m_magazine)
        {
            if (const shared_str& rocket = def_of<AmmoDef>(round.m_ammoSect).rocket; rocket.size())
                inheritedRL::SpawnRocket(rocket, this);
        }
    }

    return l_res;
};

void CWeaponRG6::Load(LPCSTR section)
{
    inheritedRL::Load(section);
    inheritedSG::Load(section);
}
void CWeaponRG6::FireStart()
{
    if (GetState() == eIdle && getRocketCount())
    {
        inheritedSG::FireStart();

        combat::Line line = LineOfFire();
        if (IsZoomed() && ParentIsActor())
            line.direction = LobbedDirection(line);
        LaunchRocket(*this, line, H_Parent()->ID());
        dropCurrentRocket();
    }
}

u8 CWeaponRG6::AddCartridge(u8 cnt)
{
    u8 t = inheritedSG::AddCartridge(cnt);
    u8 k = cnt - t;
    const shared_str& rocket = def_of<AmmoDef>(m_ammoTypes[m_ammoType]).rocket;
    while (k)
    {
        --k;
        inheritedRL::SpawnRocket(rocket, this);
    }
    return k;
}

void CWeaponRG6::OnEvent(const GameEvent& event)
{
    inheritedSG::OnEvent(event);
    switch (event.type)
    {
    case GE_OWNERSHIP_TAKE: inheritedRL::AttachRocket(event.as<GameEvent::Object>().id, this); break;
    case GE_OWNERSHIP_REJECT:
    case GE_LAUNCH_ROCKET:
    {
        bool bLaunch = (event.type == GE_LAUNCH_ROCKET);
        inheritedRL::DetachRocket(event.as<GameEvent::Release>().item, bLaunch);
    }
    break;
    }
}
