////////////////////////////////////////////////////////////////////////////
//	Module 		: stalker_movement_manager_obstacles.cpp
//	Created 	: 27.03.2007
//  Modified 	: 27.03.2007
//	Author		: Dmitriy Iassenev
//	Description : Stalker movement manager: dynamic obstacles avoidance
////////////////////////////////////////////////////////////////////////////

#include "StdAfx.h"
#include "stalker_movement_manager_obstacles.h"
#include "stalker_movement_manager_space.h"
#include "ai_space.h"
#include "ai/stalker/ai_stalker.h"
#include "restricted_object_obstacle.h"
#include "level_path_manager.h"
#include "xrAICore/Navigation/ai_object_location.h"
#include "detail_path_manager.h"
#include "stalker_animation_manager.h"
#include "doors_actor.h"
#include "doors_manager.h"
#include "movers.h"
#include "level_path_builder.h"

#include "ai_debug.h"

static const u32 fail_check_time = 1000;
static constexpr float mover_look_ahead = 1.5f; // seconds
static constexpr float mover_patience = 6.f; // seconds

stalker_movement_manager_obstacles::stalker_movement_manager_obstacles(CAI_Stalker* object)
    : inherited(object), m_last_dest_vertex_id(u32(-1)), m_last_fail_time(0), m_failed_to_build_path(false)
{
    m_doors_actor = xr_new<doors::actor>(*object);
    m_static_obstacles.construct(this, m_failed_to_build_path);
    m_dynamic_obstacles.construct(this, m_failed_to_build_path);
}

stalker_movement_manager_obstacles::~stalker_movement_manager_obstacles() { xr_delete(m_doors_actor); }
void stalker_movement_manager_obstacles::Load(LPCSTR section)
{
    inherited::Load(section);

    level_path_builder().use_delay_after_fail(false);
}

CRestrictedObject* stalker_movement_manager_obstacles::create_restricted_object()
{
    m_restricted_object =
        xr_new<CRestrictedObjectObstacle>(&object(), m_static_obstacles.active_query(), m_dynamic_obstacles.active_query());

    return (m_restricted_object);
}

void stalker_movement_manager_obstacles::rebuild_path()
{
    level_path().make_inactual();

    // building level path
    set_build_path_at_once();
    update_path();

    // building detail path
    set_build_path_at_once();
    update_path();
}

bool stalker_movement_manager_obstacles::apply_border(const obstacles_query& query)
{
    u32 start_vertex_id = object().ai_location().level_vertex_id();
    u32 dest_vertex_id = level_path().dest_vertex_id();
    CLevelGraph& graph = ai().level_graph();

    restricted_object().CRestrictedObject::add_border(start_vertex_id, dest_vertex_id);

    AREA::const_iterator B = query.area().begin(), I = B;
    AREA::const_iterator E = query.area().end();
    for (; I != E; ++I)
    {
        if ((*I == dest_vertex_id))
            continue;

        if (*I == start_vertex_id)
            continue;

        graph.set_mask_no_check(*I);
    }

    return (true);
}

void stalker_movement_manager_obstacles::remove_border(const obstacles_query& query)
{
    restricted_object().CRestrictedObject::remove_border();
    CLevelGraph& graph = ai().level_graph();
    AREA::const_iterator I = query.area().begin();
    AREA::const_iterator E = query.area().end();
    for (; I != E; ++I)
        graph.clear_mask_no_check(*I);
}

bool stalker_movement_manager_obstacles::can_build_restricted_path(const obstacles_query& query)
{
    if (!apply_border(query))
    {
        VERIFY(!restricted_object().applied());
        return (false);
    }

    using evaluator_type = SBaseParameters<float, u32, u32>;

    m_failed_to_build_path = !ai().graph_engine().search(ai().level_graph(), object().ai_location().level_vertex_id(),
        level_path().dest_vertex_id(), &m_temp_path, evaluator_type(type_max<_dist_type>, _iteration_type(-1), 4096));

    remove_border(query);

    VERIFY(!restricted_object().applied());

    return (!m_failed_to_build_path);
}

void stalker_movement_manager_obstacles::move_along_path_impl(
    CPHMovementControl* movement_control, Fvector& dest_position, float time_delta)
{
    if (psAI_Flags.test(aiObstaclesAvoidingStatic))
    {
        m_dynamic_obstacles.update();
        if (!m_dynamic_obstacles.movement_enabled())
        {
            float desirable_speed = old_desirable_speed();
            set_desirable_speed(0.f);

            inherited::move_along_path(movement_control, dest_position, time_delta);

            set_desirable_speed(desirable_speed);
            return;
        }
    }

    m_static_obstacles.update();

    if (
        (!psAI_Flags.test(aiObstaclesAvoidingStatic) && m_dynamic_obstacles.need_path_to_rebuild()) ||
        m_static_obstacles.need_path_to_rebuild())
        rebuild_path();

    inherited::move_along_path(movement_control, dest_position, time_delta);
}

void stalker_movement_manager_obstacles::move_along_path(
    CPHMovementControl* movement_control, Fvector& dest_position, float time_delta)
{
    VERIFY(m_doors_actor);

    if (!ai().doors().actualize_doors_state(*m_doors_actor, old_desirable_speed()) || waits_for_mover(time_delta))
    {
        //		Msg							( "%6d stalker %s waits for the some door to be open/closed",
        //Device.dwTimeGlobal,
        // object().cName().c_str() );
        float desirable_speed = old_desirable_speed();
        set_desirable_speed(0.f);

        inherited::move_along_path(movement_control, dest_position, time_delta);

        set_desirable_speed(desirable_speed);
        return;
    }

    if (!psAI_Flags.test(aiObstaclesAvoiding))
    {
        inherited::move_along_path(movement_control, dest_position, time_delta);
        return;
    }

    if (Device.dwTimeGlobal < (m_last_fail_time + fail_check_time))
    {
        inherited::move_along_path(movement_control, dest_position, time_delta);
        return;
    }

    if (!move_along_path())
    {
        inherited::move_along_path(movement_control, dest_position, time_delta);
        return;
    }

    move_along_path_impl(movement_control, dest_position, time_delta);
}

const float& stalker_movement_manager_obstacles::prediction_speed() const
{
    return (object().animation().target_speed());
}

void stalker_movement_manager_obstacles::remove_links(IGameObject* object)
{
    inherited::remove_links(object);
    m_static_obstacles.remove_links(object);
    m_dynamic_obstacles.remove_links(object);
}

// Every straight piece of the way ahead with the distance to its beginning, until the visitor answers that it is enough.
template <typename Visitor>
bool stalker_movement_manager_obstacles::look_along_path(float const max_distance, Visitor const& visitor) const
{
    if (!actual() || path().empty())
        return false;

    auto const& points = detail().path();
    float gone = 0.f;
    for (size_t i = detail().curr_travel_point_index(); i + 1 < points.size() && gone <= max_distance; ++i)
    {
        Fvector from = points[i].position;
        Fvector const& to = points[i + 1].position;
        if (gone == 0.f)
        {
            // Of the piece it is on only the rest is ahead.
            Fvector const way = Fvector().sub(to, from);
            float const length = way.square_magnitude();
            if (length > EPS_S)
                from.mad(way, clampr(Fvector().sub(object().Position(), from).dotproduct(way) / length, 0.f, 1.f));
        }
        float const length = from.distance_to(to);
        if (fis_zero(length))
            continue;
        if (visitor(from, to, gone, length))
            return true;
        gone += length;
    }
    return false;
}

bool stalker_movement_manager_obstacles::is_going_into(
    Mover const& mover, float const phase, float const max_distance, float const body) const
{
    MoverWalker const walker{.radius = body};
    for (size_t leaf = 0; leaf < mover.leaves.size(); ++leaf)
    {
        Fobb const box = mover.box(leaf, phase);
        if (look_along_path(max_distance, [&](Fvector const& from, Fvector const& to, float const gone, float const length) {
                std::optional<float> const met = Mover::touches(box, from, to, walker);
                return met && gone + length * *met <= max_distance;
            }))
            return true;
    }
    return false;
}

// A leaf, a gate or a platform on its way will cross the way ahead before the stalker is past it. Who is touched already
// goes on, and so does who has waited long enough.
bool stalker_movement_manager_obstacles::waits_for_mover(float const time_delta)
{
    float const speed = old_desirable_speed();
    if (!movers::any_moves() || speed < EPS_L)
    {
        m_waited = 0.f;
        return false;
    }

    Fvector const& here = object().Position();
    bool const meets = !movers::meets(here, here, 0.f, 0.f) &&
        look_along_path(speed * mover_look_ahead, [&](Fvector const& from, Fvector const& to, float const gone, float const length) {
            return movers::meets(from, to, gone / speed, (gone + length) / speed).has_value();
        });
    m_waited = meets ? m_waited + time_delta : 0.f;
    return meets && m_waited < mover_patience;
}

void stalker_movement_manager_obstacles::on_death()
{
    VERIFY(m_doors_actor);
    xr_delete(m_doors_actor);
}
