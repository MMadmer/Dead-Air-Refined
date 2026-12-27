////////////////////////////////////////////////////////////////////////////
//	Module 		: alife_monster_abstract.cpp
//	Created 	: 27.10.2005
//  Modified 	: 27.10.2005
//	Author		: Dmitriy Iassenev
//	Description : ALife mnster abstract class
////////////////////////////////////////////////////////////////////////////

#include "StdAfx.h"
#include "alife/xrServer_Objects_ALife_Monsters.h"
#include "base/ai_space.h"
#include "alife/alife_simulator.h"
#include "alife/alife_group_registry.h"
#include "alife/alife_time_manager.h"
#include "xrAICore/Navigation/game_graph.h"
#include "alife/alife_monster_brain.h"
#include "alife/alife_monster_movement_manager.h"
#include "alife/alife_monster_detail_path_manager.h"
#include "alife/alife_simulator_base.h"
#include "base/alife_space.h"
#include "alife/xrServer_Object_Base.h"
#include "alife/xrServer_Objects_ALife.h"

void CSE_ALifeMonsterAbstract::add_online(const bool& update_registries)
{
    inherited1::add_online(update_registries);
    brain().on_switch_online();
}

void CSE_ALifeMonsterAbstract::add_offline(
    const xr_vector<ALife::_OBJECT_ID>& saved_children, const bool& update_registries)
{
    inherited1::add_offline(saved_children, update_registries);
    brain().on_switch_offline();
}

void CSE_ALifeMonsterAbstract::on_register()
{
    inherited1::on_register();
    brain().on_register();
}

void CSE_ALifeMonsterAbstract::on_unregister()
{
    inherited1::on_unregister();
    brain().on_unregister();
    if (m_group_id != 0xffff)
        ai().alife().groups().object(m_group_id).unregister_member(ID);
}

void CSE_ALifeMonsterAbstract::update()
{
    if (!bfActive())
        return;

    brain().update();
}

void CSE_ALifeMonsterAbstract::on_location_change() const { brain().on_location_change(); }
OfflineLeg CSE_ALifeMonsterAbstract::outline() const { return std::as_const(*m_brain).leg(); }
bool CSE_ALifeMonsterAbstract::bfActive()
{
    CSE_ALifeGroupAbstract* l_tpALifeGroupAbstract = smart_cast<CSE_ALifeGroupAbstract*>(this);
    return (interactive() && ((l_tpALifeGroupAbstract && (l_tpALifeGroupAbstract->m_wCount > 0)) ||
                                      (!l_tpALifeGroupAbstract && (get_health() > EPS_L))));
}

Fvector CSE_ALifeMonsterAbstract::draw_level_position() const
{
    return (brain().movement().detail().draw_level_position());
}

bool CSE_ALifeMonsterAbstract::redundant() const
{
    if (g_Alive())
        return (false);

    if (m_bOnline)
        return (false);

    if (m_story_id != INVALID_STORY_ID)
        return (false);

    if (!m_game_death_time)
        return (false);

    ALife::_TIME_ID current_time = alife().time_manager().game_time();
    VERIFY2(m_game_death_time <= current_time,
        make_string("incorrect death time for monster %s[death time = %I64d][current time = %I64d]", name_replace(),
            m_game_death_time, current_time));
    if ((m_game_death_time + m_stay_after_death_time_interval) > current_time)
        return (false);

    return (true);
}
