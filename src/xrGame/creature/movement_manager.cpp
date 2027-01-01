////////////////////////////////////////////////////////////////////////////
//	Module 		: movement_manager.cpp
//	Created 	: 02.10.2001
//  Modified 	: 12.11.2003
//	Author		: Dmitriy Iassenev
//	Description : Movement manager
////////////////////////////////////////////////////////////////////////////

#include "pch_script.h"
#include "creature/movement_manager.h"
#include "creature/movement_tuning.h"
#include "alife/game_location_selector.h"
#include "creature/game_path_manager.h"
#include "level/level_path_manager.h"
#include "creature/detail_path_manager.h"
#include "creature/patrol_path_manager.h"
#include "base/xrMessages.h"
#include "xrAICore/Navigation/ai_object_location.h"
#include "creature/CustomMonster.h"
#include "alife/location_manager.h"
#include "creature/ground_route.h"
#include "base/mt_config.h"
#include "creature/doors_actor.h"
#include "base/abstract_path_manager.h"
#include "base/ai_space.h"
#include "base/detail_path_manager_space.h"
#include "base/game_event.h"
#include "object/GameObject.h"
#include "object/Level.h"
#include "level/restricted_object.h"
#include "xrNav/Path.h"
#include "alife/xrServer_Object_Base.h"

// Lain: added

using namespace MovementManager;

CMovementManager::CMovementManager(CCustomMonster* object)
    : m_path_actuality(true), m_enabled(true), m_extrapolate_path(true)
{
    VERIFY(object);
    m_object = object;
}

CMovementManager::~CMovementManager()
{
    // It lets its doors go while there is all of it to ask.
    m_doors_actor.reset();

    xr_delete(m_base_game_selector);

    xr_delete(m_restricted_object);
    xr_delete(m_location_manager);

    xr_delete(m_game_location_selector);
    xr_delete(m_game_path_manager);
    xr_delete(m_level_path_manager);
    xr_delete(m_detail_path_manager);
    xr_delete(m_patrol_path_manager);

    xr_delete(m_route);
}

void CMovementManager::Load(LPCSTR section)
{
    m_restricted_object = create_restricted_object();
    m_location_manager = xr_new<CLocationManager>(m_object);

    m_base_game_selector = xr_new<CGameVertexParams>(locations().vertex_types());

    m_game_location_selector = xr_new<CGameLocationSelector>(m_restricted_object, m_location_manager);
    m_game_path_manager = xr_new<CGamePathManager>(m_restricted_object);
    m_level_path_manager = xr_new<CLevelPathManager>();
    m_detail_path_manager = xr_new<CDetailPathManager>(m_restricted_object);
    m_patrol_path_manager = xr_new<CPatrolPathManager>(m_restricted_object, m_object);

    m_profile = {&ai().ground(), LevelGraph::link_mask(*pSettings, section, "nav_links")};
    m_route = xr_new<CGroundRoute>(*this, patience());

    extrapolate_path(false);

    locations().Load(section);

    if (pSettings->read_if_exists<bool>(section, "can_open_doors", false))
        open_doors();
}

void CMovementManager::reinit()
{
    m_speed = 0.f;
    m_path_type = ePathTypeNoPath;
    m_path_state = ePathStateDummy;
    m_path_actuality = true;
    m_speed = 0.f;
    m_old_desirable_speed = 0.f;
    m_patience = {};
    m_waits = false;
    m_build_at_once = false;

    enable_movement(true);
    game_selector().reinit(&ai().game_graph());
    detail().reinit();
    game_path().reinit(&ai().game_graph());
    level_path().reinit();
    route().drop();
    route().forget_unreachable();
    m_crossing.reset();
    patrol().reinit();

    game_selector().set_dest_path(game_path().m_path);
}

void CMovementManager::reload(LPCSTR section) { locations().reload(section); }
BOOL CMovementManager::net_Spawn(CSE_Abstract* data) { return (restrictions().net_Spawn(data)); }
void CMovementManager::net_Destroy()
{
    route().drop();
    m_crossing.reset();
    restrictions().net_Destroy();
}

CMovementManager::EPathType CMovementManager::path_type() const
{
    VERIFY(m_path_type != MovementManager::ePathTypeDummy);
    return (m_path_type);
}

void CMovementManager::set_game_dest_vertex(const GameGraph::_GRAPH_ID& game_vertex_id)
{
    game_path().set_dest_vertex(game_vertex_id);
    m_path_actuality = m_path_actuality && game_path().actual();
}

GameGraph::_GRAPH_ID CMovementManager::game_dest_vertex_id() const
{
    return (GameGraph::_GRAPH_ID(game_path().dest_vertex_id()));
}

void CMovementManager::set_level_dest_vertex(u32 const& level_vertex_id)
{
    VERIFY2(restrictions().accessible(level_vertex_id), object().cName().c_str());
    level_path().set_dest_vertex(level_vertex_id);
    m_path_actuality = m_path_actuality && level_path().actual();
}

u32 CMovementManager::level_dest_vertex_id() const { return (level_path().dest_vertex_id()); }
const xr_vector<Nav::PathPoint>& CMovementManager::path() const { return (detail().path()); }
void CMovementManager::update_path()
{
    if (!enabled() || m_crossing || route().waits())
        return;

    if (!game_path().evaluator())
        game_path().set_evaluator(base_game_params());

    if (!restrictions().actual())
    {
        m_path_actuality = false;
    }

    restrictions().actual(true);

    if (!actual())
    {
        game_path().make_inactual();
        level_path().make_inactual();
        patrol().make_inactual();
        switch (m_path_type)
        {
        case ePathTypeGamePath:
        {
            m_path_state = ePathStateSelectGameVertex;
            break;
        }
        case ePathTypeLevelPath:
        {
            m_path_state = ePathStateBuildLevelPath;
            if (!restrictions().accessible(level_path().dest_vertex_id()))
            {
                Fvector temp;
                level_path().set_dest_vertex(restrictions().accessible_nearest(
                    ai().level_graph().vertex_position(level_path().dest_vertex_id()), temp));
                detail().set_dest_position(temp);
            }
            else
            {
                if (!restrictions().accessible(detail().dest_position()))
                {
                    detail().set_dest_position(ai().level_graph().vertex_position(level_path().dest_vertex_id()));
                }
            }
            break;
        }
        case ePathTypePatrolPath:
        {
            m_path_state = ePathStateSelectPatrolPoint;
            break;
        }
        case ePathTypeNoPath:
        {
            m_path_state = ePathStateDummy;
            break;
        }
        default: NODEFAULT;
        }
        m_path_actuality = true;
    }

    switch (m_path_type)
    {
    case ePathTypeGamePath:
    {
        process_game_path();
        break;
    }
    case ePathTypeLevelPath:
    {
        process_level_path();
        break;
    }
    case ePathTypePatrolPath:
    {
        process_patrol_path();
        break;
    }
    case ePathTypeNoPath: { break;
    }
    default: NODEFAULT;
    }

    m_build_at_once = false;
}

bool CMovementManager::actual_all() const
{
    if (!m_path_actuality)
        return (false);
    switch (m_path_type)
    {
    case ePathTypeGamePath: return (game_path().actual() && level_path().actual() && detail().actual());
    case ePathTypeLevelPath: return (level_path().actual() && detail().actual());
    case ePathTypePatrolPath: return (patrol().actual() && level_path().actual() && detail().actual());
    case ePathTypeNoPath: return (detail().actual());
    default: NODEFAULT;
    }
}

void CMovementManager::teleport(u32 game_vertex_id)
{
    GameGraph::_GRAPH_ID _game_vertex_id = (GameGraph::_GRAPH_ID)game_vertex_id;
    u32 _level_vertex_id = ai().game_graph().vertex(_game_vertex_id)->level_vertex_id();
    Fvector position = ai().game_graph().vertex(_game_vertex_id)->level_point();
    Level().Post(
        { GE_TELEPORT_OBJECT, object().ID(), GameEvent::Teleport{ _game_vertex_id, _level_vertex_id, position } });
}

void CMovementManager::clear_path()
{
    m_detail_path_manager->m_path.clear();
    route().drop_line();
}

bool CMovementManager::link_ahead() const { return m_profile.links && level_path().actual() && !level_path().completed(); }

bool CMovementManager::distance_to_destination_greater(const float& distance_to_check) const
{
    if (path().size() < 2 || link_ahead())
        return (true);

    if (path_completed())
        return (true);

    float accumulator = 0.f;
    for (size_t i = detail().curr_travel_point_index(); i + 1 < detail().path().size(); ++i)
    {
        accumulator += detail().path()[i].position.distance_to(detail().path()[i + 1].position);
        if (accumulator >= distance_to_check)
            return (true);
    }

    return (false);
}

void CMovementManager::on_restrictions_change()
{
    m_path_actuality = false;
    route().drop();
    route().forget_unreachable();
}

void CMovementManager::on_carried_away()
{
    route().drop();
    m_crossing.reset();
    m_path_actuality = false;
    m_waits = false;
    m_speed = 0.f;
}

bool CMovementManager::can_use_distributed_computations(u32 option) const
{
    return (!m_build_at_once && g_mt_config.test(option) && !object().getDestroy());
}

Fvector CMovementManager::on_frame(GroundDrive& drive, float time_delta)
{
    if (enabled() && (m_path_state != ePathStatePathVerification) && (m_path_state != ePathStatePathCompleted))
        update_path();

    m_waits = false;
    return move_along_path(drive, time_delta);
}

void CMovementManager::on_travel_point_change(const u32& previous_travel_point_index)
{
    detail().on_travel_point_change(previous_travel_point_index);
}

bool CMovementManager::enabled() const { return m_enabled && !object().animation_movement(); }

void CMovementManager::enable_movement(const bool enabled)
{
    const bool could = this->enabled();
    m_enabled = enabled;
    enabled_changed(could);
}

void CMovementManager::enabled_changed(const bool could)
{
    if (could == enabled())
        return;
    if (could)
        m_on_disable_object_position = object().Position();
    else
        look_where_it_stands();
}

void CMovementManager::look_where_it_stands()
{
    if (!object().Position().similar(m_on_disable_object_position))
        m_path_actuality = false;
    m_on_disable_object_position = object().Position();
}

CRestrictedObject* CMovementManager::create_restricted_object() { return (xr_new<CRestrictedObject>(m_object)); }
Nav::Patience CMovementManager::patience() const
{
    return {.failures = 1, .rest = g_movement_tuning->no_way_rest};
}
bool CMovementManager::find_way(CGroundRoute& route, bool) { return route.search() != Nav::Outcome::More; }

Fvector CMovementManager::predict_position(const float& time_delta) const
{
    u32 travel_point = detail().m_current_travel_point;
    return Nav::ahead(detail().path(), object().Position(), travel_point, prediction_speed() * time_delta);
}

const float& CMovementManager::prediction_speed() const { return (old_desirable_speed()); }
Fvector CMovementManager::target_position() const
{
    if (detail().path().empty())
        return (object().Position());

    return (detail().path()[detail().last_patrol_point()].position);
}
