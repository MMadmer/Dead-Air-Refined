// Copyright (c) 2026 Grizzly
// Released under the MIT licence, see License.txt
#include "StdAfx.h"

#include "creature/ai/monsters/parts/disarm.h"
#include "creature/ai/monsters/anti_aim_ability.h"
#include "creature/ai/monsters/basemonster/base_monster.h"
#include "player/Actor.h"
#include "player/ActorCondition.h"
#include "item/Inventory.h"
#include "item/Weapon.h"
#include "xrEngine/xr_level_controller.h"
#include "level/Actor_Flags.h"
#include "object/EntityCondition.h"
#include "object/GameObject.h"
#include "item/InventoryOwner.h"
#include "object/PhysicsShellHolder.h"
#include "base/inventory_space.h"
#include "xrCore/Tuning.h"

namespace
{
struct DisarmingRules
{
    float breath_per_weight, drops_under, drop_speed;
    void Read(const Tuning::Section& in)
    {
        in(breath_per_weight, "breath_per_weight");
        in(drops_under, "drops_under");
        in(drop_speed, "drop_speed");
    }
};
const Tuning::Table<DisarmingRules> g_disarming{"engine_special_blows_disarming"};
} // namespace

void Disarm::load(pcstr section)
{
    m_breath_per_weight =
        pSettings->read_if_exists<float>(section, "weight_to_stamina_hit", g_disarming->breath_per_weight);
    m_drops_under = pSettings->read_if_exists<float>(section, "weapon_drop_stamina_k", g_disarming->drops_under);
    m_drop_speed = pSettings->read_if_exists<float>(section, "weapon_drop_velocity", g_disarming->drop_speed);
}

void Disarm::reinit()
{
    if (anti_aim_ability* const ability = body.get_anti_aim())
        ability->set_callback(MakeDelegate<&Disarm::strike>(this));
}

void Disarm::strike()
{
    if (GodMode())
        return;
    CActor& actor = *Actor();
    CWeapon* const weapon = smart_cast<CWeapon*>(actor.inventory().ActiveItem());
    if (!weapon)
        return;

    const float cost = weapon->Weight() * m_breath_per_weight;
    const bool drops = actor.conditions().GetPower() < cost * m_drops_under;
    actor.conditions().PowerHit(cost, false);
    if (!drops)
        return;

    Fvector away = actor.Direction();
    away.y = _abs(away.y);
    weapon->LaunchWith(away.normalize().mul(m_drop_speed));
    if (!actor.inventory().Action(u16(kDROP), CMD_STOP))
        actor.g_PerformDrop();
}
