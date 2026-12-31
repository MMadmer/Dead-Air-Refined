////////////////////////////////////////////////////////////////////////////
//	Module 		: alife_monster_base.cpp
//	Created 	: 07.02.2007
//  Modified 	: 07.02.2007
//	Author		: Dmitriy Iassenev
//	Description : ALife mnster base class
////////////////////////////////////////////////////////////////////////////

#include "StdAfx.h"
#include "alife/xrServer_Objects_ALife_Monsters.h"
#include "alife/alife_simulator.h"
#include "alife/alife_simulator_base.h"
#include "base/alife_space.h"
#include "alife/xrServer_Object_Base.h"
#include "alife/xrServer_Objects_ALife.h"

void CSE_ALifeMonsterBase::on_spawn()
{
    inherited1::on_spawn();

    if (!pSettings->line_exist(s_name, "Spawn_Inventory_Item_Section"))
        return;

    LPCSTR item_section = pSettings->r_string(s_name, "Spawn_Inventory_Item_Section");
    float spawn_probability = pSettings->r_float(s_name, "Spawn_Inventory_Item_Probability");
    float probability = Random.randF();
    if ((probability >= spawn_probability) && !fsimilar(spawn_probability, 1.f))
        return;

    alife().spawn_item(item_section, o_Position, m_tNodeID, m_tGraphID, ID)->ID_Parent = ID;
}
