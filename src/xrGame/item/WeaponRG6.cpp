#include "StdAfx.h"
#include "item/WeaponRG6.h"
#include "base/ammo_def.h"
#include "base/Cartridge.h"
#include "base/combat/Damage.h"
#include "base/combat/WeaponMount.h"
#include "base/game_event.h"
#include "object/GameObject.h"
#include "item/HudItem.h"
#include "base/section_defs.h"
#include "item/Weapon.h"
#include "item/WeaponMagazined.h"
#include "item/WeaponShellLoaded.h"
#include "base/xrMessages.h"
#include "alife/xrServer_Object_Base.h"
#include "xrServices/BugReportService.h"

CWeaponRG6::~CWeaponRG6() {}
bool CWeaponRG6::net_Spawn(CSE_Abstract* DC)
{
    bool l_res = inheritedSG::net_Spawn(DC);
    if (!l_res)
        return l_res;

    if (GetAmmoElapsed() && !getCurrentRocket())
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
