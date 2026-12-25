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

void ExhaustingBlows::load(pcstr section)
{
    m_breath = pSettings->read_if_exists<float>(section, "stamina_hit", 0.2f);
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
