// Copyright (c) 2026 Grizzly
// Released under the MIT licence, see License.txt
#include "StdAfx.h"

#include "ai/monsters/parts/exhausting_blows.h"
#include "Actor.h"
#include "ActorCondition.h"
#include "Inventory.h"
#include "xrEngine/xr_level_controller.h"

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
