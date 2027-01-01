// Copyright (c) 2026 Grizzly
// Released under the MIT licence, see License.txt
#include "StdAfx.h"

#include "creature/ai/monsters/parts/shield.h"
#include "creature/ai/monsters/basemonster/base_monster.h"
#include "base/Hit.h"
#include "item/Inventory.h"
#include "object/ParticlesObject.h"
#include "item/Weapon.h"
#include "creature/ai/monsters/monster_enemy_manager.h"
#include "object/entity_alive.h"
#include "item/HudItem.h"
#include "item/InventoryOwner.h"
#include "object/ParticlesPlayer.h"
#include "object/ShootingObject.h"
#include "xrEngine/IGame_Persistent.h"
#include "xrCore/Tuning.h"

namespace
{
struct GraviShieldRules
{
    u32 rest, lasts, glow_period;
    void Read(const Tuning::Section& in)
    {
        in(rest, "rest");
        in(lasts, "lasts");
        in(glow_period, "glow_period");
    }
};
const Tuning::Table<GraviShieldRules> g_gravi_shield{"engine_gravi_shield"};
} // namespace

void Shield::load(pcstr section)
{
    m_numbers.rest = pSettings->read_if_exists<u32>(section, "shield_cooldown", g_gravi_shield->rest);
    m_numbers.lasts = pSettings->read_if_exists<u32>(section, "shield_time", g_gravi_shield->lasts);
    m_numbers.glow = pSettings->read_if_exists<pcstr>(section, "shield_keep_particle", nullptr);
    m_numbers.glow_period =
        pSettings->read_if_exists<u32>(section, "shield_keep_particle_period", g_gravi_shield->glow_period);
    m_numbers.sparkle = pSettings->r_string(section, "Particle_Shield");
}

bool Shield::takes(const SHit& hit)
{
    // The pellets of one shot sparkle once.
    const bool first = Device.dwFrame != m_hit_frame;
    m_hit_frame = Device.dwFrame;
    if (!m_up)
        return true;

    if (first && hit.hit_type == ALife::eHitTypeFireWound)
    {
        Fmatrix place;
        CParticlesPlayer::MakeXFORM(&body, hit.bone(), hit.dir, hit.p_in_bone_space, place);
        CParticlesObject* const particles = CParticlesObject::Create(m_numbers.sparkle, TRUE);
        particles->UpdateParent(place, zero_vel);
        g_pGamePersistent->ps_schedule_play(particles);
    }
    return false;
}

bool Shield::is_needless() const
{
    const CEntityAlive* const enemy = body.EnemyMan.get_enemy();
    if (!enemy)
        return true;

    // Who hides his weapon is not trusted: he would only have to take it out again.
    const CInventoryOwner* const owner = smart_cast<const CInventoryOwner*>(enemy);
    const CWeapon* const weapon = owner ? smart_cast<CWeapon*>(owner->inventory().ActiveItem()) : nullptr;
    return weapon && weapon->GetState() == CWeapon::eReload;
}
