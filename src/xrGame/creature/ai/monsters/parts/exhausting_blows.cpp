// Copyright (c) 2026 Grizzly
// Released under the MIT licence, see License.txt
#include "StdAfx.h"

#include "creature/ai/monsters/parts/exhausting_blows.h"
#include "player/Actor.h"
#include "player/ActorCondition.h"
#include "item/Inventory.h"
#include "xrEngine/xr_level_controller.h"
#include "level/Actor_Flags.h"
#include "object/Entity.h"
#include "object/EntityCondition.h"
#include "item/InventoryOwner.h"
#include "base/inventory_space.h"
#include "xrCore/Tuning.h"

namespace
{
struct ExhaustingBlowsRules
{
    float breath;
    void Read(const Tuning::Section& in)
    {
        in(breath, "breath");
    }
};
const Tuning::Table<ExhaustingBlowsRules> g_exhausting_blows{"engine_special_blows_exhausting"};
} // namespace

void ExhaustingBlows::load(pcstr section)
{
    m_breath = pSettings->read_if_exists<float>(section, "stamina_hit", g_exhausting_blows->breath);
}

void ExhaustingBlows::on_blow(const CEntity* struck, float& /*impulse*/)
{
    CActor* const actor = Actor();
    if (!actor || struck != actor || GodMode())
        return;

    actor->conditions().PowerHit(m_breath, false);
    if (actor->conditions().GetPower() < m_breath && !actor->inventory().Action(u16(kDROP), CMD_STOP))
        actor->g_PerformDrop();
}
