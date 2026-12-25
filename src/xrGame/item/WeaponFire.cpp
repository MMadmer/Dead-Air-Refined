// WeaponFire.cpp: implementation of the CWeapon class.
// function responsible for firing with CWeapon
//////////////////////////////////////////////////////////////////////

#include "StdAfx.h"
#include "item/Weapon.h"
#include "object/ParticlesObject.h"
#include "base/Cartridge.h"
#include "base/combat/WeaponCore.h"
#include "base/combat/WeaponMount.h"
#include "base/combat/WeaponStats.h"
#include "object/GameObject.h"
#include "item/inventory_item.h"
#include "object/ShootingObject.h"
#include "base/weapon_def.h"

#define FLAME_TIME 0.05f

// Upgrade deltas are summed straight onto the base value, and several stock reliability
// trees (SKS, G43, M249) add up past zero. A negative wear per shot repairs the weapon as
// it fires and collapses the fault divisors in TryAddConditionFailure to one, which is a
// guaranteed jam every shot - the original divided by it outright. Zero is the floor.
float CWeapon::GetWeaponDeterioration() { return _max(0.f, m_stats.wear); }
void CWeapon::FireTrace(const combat::Line& line)
{
    VERIFY(m_magazine.size());

    CCartridge& l_cartridge = m_magazine.back();
    VERIFY(u16(-1) != l_cartridge.bullet_material_idx);
    //-------------------------------------------------------------
    bool is_tracer = m_weapon_def->tracers && !!l_cartridge.m_flags.test(CCartridge::cfTracer);

    l_cartridge.m_flags.set(CCartridge::cfTracer, is_tracer);
    if (m_weapon_def->tracer_color)
        l_cartridge.param_s.u8ColorID = *m_weapon_def->tracer_color;
    //-------------------------------------------------------------
    //повысить изношенность оружия с учетом влияния конкретного патрона
    //	float Deterioration = GetWeaponDeterioration();
    //	Msg("Deterioration = %f", Deterioration);
    // Mechanical faults accelerate wear while keeping the original serialized fault mask unchanged.
    const u32 condition_type = GetConditionType();
    const float fault_wear_multiplier = 1.f +
        0.2f * static_cast<float>((condition_type & (1u << 0)) != 0) +
        0.4f * static_cast<float>((condition_type & (1u << 1)) != 0) +
        0.1f * static_cast<float>((condition_type & (1u << 8)) != 0) +
        0.1f * static_cast<float>((condition_type & (1u << 13)) != 0);
    ChangeCondition(-GetWeaponDeterioration() * l_cartridge.param_s.impair * fault_wear_multiplier);

    const float fire_disp = GetFireDispersion(true);

    //выстерлить пулю (с учетом возможной стрельбы дробью)
    FireBullets(line, fire_disp, l_cartridge,
        {
            .shooter = H_Parent()->ID(),
            .weapon = ID(),
            .number = iAmmoElapsed,
            .pellets = u32(std::max(l_cartridge.param_s.buckShot, 0)),
        });

    StartShotParticles();

    if (m_weapon_def->flashes)
        Light_Start();

    // Ammo
    m_magazine.pop_back();
    --iAmmoElapsed;
    WeightChanged();

    VERIFY((u32)iAmmoElapsed == m_magazine.size());
}

void CWeapon::StopShooting()
{
    //	SetPending			(TRUE);

    //принудительно останавливать зацикленные партиклы
    if (m_pFlameParticles && m_pFlameParticles->IsLooped())
        StopFlameParticles();

    m_core.release();
}

void CWeapon::FireEnd()
{
    CShootingObject::FireEnd();
    StopShotEffector();
}

void CWeapon::StartFlameParticles2()
{
    CShootingObject::StartParticles(m_pFlameParticles2, m_weapon_def->second_flame.c_str(), get_LastFP2());
}
void CWeapon::StopFlameParticles2() { CShootingObject::StopParticles(m_pFlameParticles2); }
void CWeapon::UpdateFlameParticles2()
{
    if (m_pFlameParticles2)
        CShootingObject::UpdateParticles(m_pFlameParticles2, get_LastFP2());
}
