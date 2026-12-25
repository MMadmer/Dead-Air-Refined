// WeaponDispersion.cpp: разбос при стрельбе
//
//////////////////////////////////////////////////////////////////////

#include "StdAfx.h"

#include "item/Weapon.h"
#include "item/InventoryOwner.h"
#include "base/Cartridge.h"
#include "base/combat/WeaponStats.h"
#include "object/GameObject.h"
#include "object/ShootingObject.h"
#include "base/weapon_def.h"

#include "item/inventory_item_impl.h"

//возвращает 1, если оружие в отличном состоянии и >1 если повреждено
float CWeapon::GetConditionDispersionFactor() const
{
    return (1.f + m_stats.worn_dispersion * (1.f - GetCondition()));
}

float CWeapon::GetFireDispersion(bool with_cartridge, bool for_crosshair)
{
    if (!with_cartridge)
        return GetFireDispersion(1.0f, for_crosshair);
    if (!m_magazine.empty())
        m_fCurrentCartirdgeDisp = m_magazine.back().param_s.kDisp;
    return GetFireDispersion(m_fCurrentCartirdgeDisp, for_crosshair);
}

float CWeapon::GetBaseDispersion(float cartridge_k)
{
    float condition_penalty = 0.f;
    if (m_condition_type & 0x40)
        condition_penalty += 0.025f;
    if (m_condition_type & 0x80)
        condition_penalty += 0.025f;
    if (m_condition_type & 0x400)
        condition_penalty += 0.025f;
    if (m_condition_type & 0x800)
        condition_penalty += 0.05f;
    if (m_condition_type & 0x1000)
        condition_penalty += 0.1f;

    return m_stats.dispersion * m_silencing.dispersion * cartridge_k + condition_penalty;
}

//текущая дисперсия (в радианах) оружия с учетом используемого патрона
float CWeapon::GetFireDispersion(float cartridge_k, bool for_crosshair)
{
    //учет базовой дисперсии, состояние оружия и влияение патрона
    float fire_disp = GetBaseDispersion(cartridge_k);

    //вычислить дисперсию, вносимую самим стрелком
    if (H_Parent())
    {
        // a weapon can be held by a box or an anomaly - not an inventory owner
        const CInventoryOwner* pOwner = smart_cast<const CInventoryOwner*>(H_Parent());
        if (pOwner)
            fire_disp += pOwner->GetWeaponAccuracy();
    }

    return fire_disp;
}

//////////////////////////////////////////////////////////////////////////
// Для эффекта отдачи оружия
void CWeapon::AddShotEffector()
{
    if (CInventoryOwner* owner = inventory_owner())
        owner->on_weapon_shot_start(this);
}
void CWeapon::RemoveShotEffector()
{
    CInventoryOwner* pInventoryOwner = smart_cast<CInventoryOwner*>(H_Parent());
    if (pInventoryOwner)
        pInventoryOwner->on_weapon_shot_remove(this);
}

void CWeapon::ClearShotEffector()
{
    CInventoryOwner* pInventoryOwner = smart_cast<CInventoryOwner*>(H_Parent());
    if (pInventoryOwner)
        pInventoryOwner->on_weapon_hide(this);
}

void CWeapon::StopShotEffector()
{
    CInventoryOwner* pInventoryOwner = smart_cast<CInventoryOwner*>(H_Parent());
    if (pInventoryOwner)
        pInventoryOwner->on_weapon_shot_stop();
}
