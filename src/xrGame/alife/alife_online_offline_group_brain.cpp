////////////////////////////////////////////////////////////////////////////
//	Module 		: alife_online_offline_group_brain.cpp
//	Created 	: 25.10.2005
//  Modified 	: 25.10.2005
//	Author		: Dmitriy Iassenev
//	Description : ALife Online Offline Group brain class
////////////////////////////////////////////////////////////////////////////

#include "StdAfx.h"
#include "alife/alife_online_offline_group_brain.h"
#include "Common/object_broker.h"
#include "alife/xrServer_Objects_ALife_Monsters.h"

#include "alife/alife_monster_movement_manager.h"
#include "alife/alife_monster_detail_path_manager.h"
#include "base/movement_manager_space.h"
#include "alife/alife_object_registry.h"
#include "alife/alife_simulator.h"
#include "alife/alife_smart_terrain_task.h"
#include "alife/alife_time_manager.h"
#include "alife/life_facts.h"
#include "alife/life_view.h"
#include "alife/offline_leg.h"
#include "alife/xrServer_Object_Base.h"
#include "base/ai_space.h"
#include "xrAICore/Navigation/game_graph.h"
#include "xrCore/Tuning.h"

#include <algorithm>
#include <utility>

CALifeOnlineOfflineGroupBrain::CALifeOnlineOfflineGroupBrain(object_type* object)
{
    VERIFY(object);
    m_object = object;

    m_movement_manager = xr_new<CALifeMonsterMovementManager>(object);
}

CALifeOnlineOfflineGroupBrain::~CALifeOnlineOfflineGroupBrain()
{
    xr_delete(m_movement_manager);
}

OfflineLeg CALifeOnlineOfflineGroupBrain::leg() const
{
    if (!m_led_by_script)
        return leg_of_life();
    return m_idle ? OfflineLeg{} : std::as_const(*m_movement_manager).leg();
}

OfflineLeg CALifeOnlineOfflineGroupBrain::leg_of_life() const
{
    OfflineLeg leg;
    const LifeView::World& world = LifeView::Now();
    const life::Index company = world ? world.state->company_of(object().ID) : life::none;
    if (company == life::none)
        return leg;

    const life::read::Whereabouts where =
        life::read::where(*world.state, *world.map, *world.rules, company, LifeView::Moment());
    if (where.to == life::none)
        return leg;

    leg.walks = true;
    leg.next = GameGraph::_GRAPH_ID(where.to);
    leg.walked = where.walked;
    leg.speed = where.pace * ai().alife().time_manager().normal_time_factor();
    if (const life::Index goal = world.state->companies[company].goal; goal < world.map->places.size())
    {
        const life::Place& place = world.map->places[goal];
        leg.ends = place.vertex == where.to;
        leg.end.set(place.x, place.y, place.z);
        if (const auto* const terrain = ai().alife().objects().object(place.object, true))
            leg.end_node = terrain->m_tNodeID;
        else
            leg.ends = false;
    }
    return leg;
}

void CALifeOnlineOfflineGroupBrain::led_by_script(const bool led)
{
    if (m_led_by_script == led)
        return;
    m_led_by_script = led;
    m_idle = false;
    if (!led)
        return;
    // A walker counts the time since its last step, and the life has carried the group on meanwhile.
    xr_delete(m_movement_manager);
    m_movement_manager = xr_new<CALifeMonsterMovementManager>(m_object);
}

bool IsLedByScript(const u16 squad)
{
    const CALifeSimulator* const alife = squad != u16(-1) ? ai().get_alife() : nullptr;
    const auto* const group =
        alife ? smart_cast<const CSE_ALifeOnlineOfflineGroup*>(alife->objects().object(squad, true)) : nullptr;
    return group && group->brain().led_by_script();
}

namespace
{
// configs\engine\squad_places.ltx
struct SquadBorders
{
    u32 asked_again;

    void Read(const Tuning::Section& in)
    {
        in(asked_again, "asked_again");
    }
};
const Tuning::Table<SquadBorders> g_squad_borders{"engine_squad_borders"};
} // namespace

void CALifeOnlineOfflineGroupBrain::ask_borders()
{
    if (m_borders_asked && Device.dwTimeGlobal - m_borders_asked < g_squad_borders->asked_again)
        return;
    m_borders_asked = std::max(Device.dwTimeGlobal, 1u);
    m_may_online = object().can_switch_online();
    m_may_offline = object().can_switch_offline();
}

bool CALifeOnlineOfflineGroupBrain::may_go_online()
{
    ask_borders();
    return m_may_online && object().CSE_ALifeObject::can_switch_online();
}

bool CALifeOnlineOfflineGroupBrain::may_go_offline()
{
    ask_borders();
    return m_may_offline && object().CSE_ALifeObject::can_switch_offline();
}

void CALifeOnlineOfflineGroupBrain::on_location_change()
{
    // What the life has done itself it knows.
    if (object().m_bOnline || m_led_by_script)
        LifeFacts::Moved(object());
}

void CALifeOnlineOfflineGroupBrain::update()
{
    if (!m_led_by_script)
        return;

    CALifeSmartTerrainTask* const task = object().get_current_task();
    const bool idle = !task;
    if (idle && !m_idle)
        Msg("! group [%s] has no task and stays where it is", object().name_replace());
    m_idle = idle;
    if (idle)
        return;

    movement().path_type(MovementManager::ePathTypeGamePath);
    movement().detail().target(*task);
    movement().update();
}
