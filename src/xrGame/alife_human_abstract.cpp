////////////////////////////////////////////////////////////////////////////
//	Module 		: alife_human_abstract.cpp
//	Created 	: 27.10.2005
//  Modified 	: 27.10.2005
//	Author		: Dmitriy Iassenev
//	Description : ALife human abstract class
////////////////////////////////////////////////////////////////////////////

#include "StdAfx.h"
#include "xrServer_Objects_ALife_Monsters.h"
#include "alife_human_brain.h"
#include "xrServerEntities/alife_monster_brain.h"
#include "xrServerEntities/alife_space.h"
#include "xrServerEntities/xrServer_Objects_ALife.h"

void CSE_ALifeHumanAbstract::update()
{
    if (!bfActive())
        return;

    brain().update();
}

void CSE_ALifeHumanAbstract::on_register()
{
    inherited2::on_register();
    // because we need to load profile to setup graph vertex masks
    specific_character();
}

void CSE_ALifeHumanAbstract::on_unregister() { inherited2::on_unregister(); }
void CSE_ALifeHumanAbstract::spawn_supplies()
{
    specific_character();
    inherited1::spawn_supplies();
    inherited2::spawn_supplies();
}

void CSE_ALifeHumanAbstract::add_online(const bool& update_registries)
{
    CSE_ALifeTraderAbstract::add_online(update_registries);
    brain().on_switch_online();
}

void CSE_ALifeHumanAbstract::add_offline(
    const xr_vector<ALife::_OBJECT_ID>& saved_children, const bool& update_registries)
{
    CSE_ALifeTraderAbstract::add_offline(saved_children, update_registries);
    brain().on_switch_offline();
}
