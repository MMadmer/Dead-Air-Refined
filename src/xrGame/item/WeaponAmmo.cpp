#include "StdAfx.h"
#include "item/WeaponAmmo.h"
#include "xrPhysics/PhysicsShell.h"
#include "alife/xrServer_Objects_ALife_Items.h"
#include "item/Inventory.h"
#include "item/Weapon.h"
#include "base/ammo_def.h"
#include "base/Cartridge.h"
#include "object/GameObject.h"
#include "item/physic_item.h"
#include "base/section_defs.h"
#include "base/inventory_space.h"
#include "alife/xrServer_Object_Base.h"
#include "xrScriptEngine/script_function.hpp"
#include "item/carried_data.h"

#include <optional>

void CCartridge::Load(const shared_str& section, u8 LocalAmmoType)
{
    *this = def_of<AmmoDef>(section).round;
    R_ASSERT3(m_ammoSect.size(), "There is no such ammunition", section.c_str());
    m_LocalAmmoType = LocalAmmoType;
}

float CCartridge::Weight() const { return m_ammoSect.size() ? def_of<AmmoDef>(m_ammoSect).round_weight : 0.f; }

void CWeaponAmmo::Load(LPCSTR section)
{
    inherited::Load(section);
    m_ammo_def = &def_of<AmmoDef>(m_section_id);
    m_boxSize = m_boxCurr = m_ammo_def->box_size;
}

bool CWeaponAmmo::net_Spawn(CSE_Abstract* DC)
{
    BOOL bResult = inherited::net_Spawn(DC);
    CSE_Abstract* e = (CSE_Abstract*)(DC);
    CSE_ALifeItemAmmo* l_pW = smart_cast<CSE_ALifeItemAmmo*>(e);
    m_boxCurr = l_pW->a_elapsed;

    if (m_boxCurr > m_boxSize)
        l_pW->a_elapsed = m_boxCurr = m_boxSize;

    return bResult;
}

void CWeaponAmmo::net_Destroy() { inherited::net_Destroy(); }
void CWeaponAmmo::OnH_B_Chield() { inherited::OnH_B_Chield(); }
void CWeaponAmmo::OnH_B_Independent(bool just_before_destroy)
{
    if (!Useful())
    {
        DestroyObject();
        m_ready_to_destroy = true;
    }
    inherited::OnH_B_Independent(just_before_destroy);
}

bool CWeaponAmmo::Useful() const { return m_boxCurr || m_ammo_def->keep_empty; }

bool CWeaponAmmo::Get(CCartridge& cartridge)
{
    if (!m_boxCurr)
        return false;
    cartridge.Load(m_section_id, cartridge.m_LocalAmmoType);
    SetRounds(m_boxCurr - 1);
    return true;
}

void CWeaponAmmo::renderable_Parts(SceneParts& parts)
{
    if (!m_ready_to_destroy)
        inherited::renderable_Parts(parts);
}

void CWeaponAmmo::UpdateCL()
{
    VERIFY2(_valid(renderable.xform), cName().c_str());
    inherited::UpdateCL();
    VERIFY2(_valid(renderable.xform), cName().c_str());

    VERIFY2(_valid(renderable.xform), cName().c_str());
}

void CWeaponAmmo::net_Export(NET_Packet& P)
{
    inherited::net_Export(P);

    P.w_u16(m_boxCurr);
}

CInventoryItem* CWeaponAmmo::can_make_killing(const CInventory* inventory) const
{
    VERIFY(inventory);

    for (const PIItem item : inventory->m_all)
    {
        CWeapon* weapon = smart_cast<CWeapon*>(item);
        if (!weapon)
            continue;
        xr_vector<shared_str>::const_iterator i =
            std::find(weapon->m_ammoTypes.begin(), weapon->m_ammoTypes.end(), cNameSect());
        if (i != weapon->m_ammoTypes.end())
            return (weapon);
    }

    return (nullptr);
}

float CWeaponAmmo::OwnWeight() const
{
    if (m_ammo_def->weighs_by_round)
        return m_ammo_def->empty_weight + inherited::OwnWeight() * m_boxCurr;

    return m_boxSize ? inherited::OwnWeight() * static_cast<float>(m_boxCurr) / m_boxSize : 0.f;
}

// The share of the price of rounds that a script asks for. Windows look at prices in every frame: an answer serves for a while.
static float rounds_price_share()
{
    static CScriptFunction<float> ask("actor_menu_inventory.CWeaponAmmo_GetCost");
    static float share = 1.f;
    static std::optional<u32> asked;
    if (asked && Device.dwTimeContinual - *asked < g_trade_shelf->price_asked_every)
        return share;

    asked = Device.dwTimeContinual;
    share = ask.find() ? ask() : 1.f;
    if (!std::isfinite(share) || share < 0.f)
    {
        GEnv.ScriptEngine->script_log(LuaMessageType::Error,
            "actor_menu_inventory.CWeaponAmmo_GetCost is no share of a price: %f", share);
        share = 1.f;
    }
    return share;
}

u32 CWeaponAmmo::OwnCost() const
{
    return m_ammo_def->price_of(inherited::OwnCost(), m_boxCurr, rounds_price_share());
}
