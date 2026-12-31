////////////////////////////////////////////////////////////////////////////
//	Module 		: alife_human_abstract.cpp
//	Created 	: 27.10.2005
//  Modified 	: 27.10.2005
//	Author		: Dmitriy Iassenev
//	Description : ALife human abstract class
////////////////////////////////////////////////////////////////////////////

#include "StdAfx.h"
#include "alife/xrServer_Objects_ALife_Monsters.h"
#include "alife/alife_human_brain.h"
#include "alife/alife_monster_brain.h"
#include "base/alife_space.h"
#include "alife/xrServer_Objects_ALife.h"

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
