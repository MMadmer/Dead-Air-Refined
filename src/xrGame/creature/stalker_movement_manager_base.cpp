////////////////////////////////////////////////////////////////////////////
//	Module 		: stalker_movement_manager_base.cpp
//	Created 	: 27.12.2003
//  Modified 	: 13.02.2008
//	Author		: Dmitriy Iassenev
//	Description : stalker movement manager base class
////////////////////////////////////////////////////////////////////////////

#include "StdAfx.h"
#include "creature/stalker_movement_manager_base.h"
#include "base/stalker_movement_manager_space.h"
#include "creature/script_entity_action.h"
#include "creature/sight_manager.h"
#include "creature/detail_path_manager.h"
#include "level/level_path_manager.h"
#include "base/movement_manager_space.h"
#include "xrAICore/Navigation/ai_object_location.h"
#include "creature/stalker_velocity_holder.h"
#include "creature/stalker_velocity_collection.h"
#include "base/ai_space.h"
#include "object/GameObject.h"
#include "object/PHMovementControl.h"
#include "level/restricted_object.h"
#include "object/script_entity.h"
#include "creature/script_movement_action.h"
#include "creature/drives/ground_drive.h"
#include "creature/stalker_animation_gait.h"
#include "creature/stalker_animation_manager.h"
#include "xrNav/Path.h"
#include "creature/ai/stalker/ai_stalker.h"
#include "xrCore/Tuning.h"

using namespace StalkerMovement;

extern bool show_restrictions(CRestrictedObject* object);

namespace
{
// configs\engine\stalker_movement.ltx; angles in radians
struct TurnsData
{
    // What a way is laid by and what he turns by on it, a second.
    Fvector2 stands_free, stands;
    Fvector2 walks_free, runs_free, runs_in_panic;
    Fvector2 walks_in_danger, walks_crouched_in_danger, runs_in_danger, runs_crouched_in_danger;

    void Read(const Tuning::Section& in)
    {
        const auto read = [&in](Fvector2& turns, const pcstr key) {
            in(turns, key);
            turns.set(deg2rad(turns.x), deg2rad(turns.y));
        };
        read(stands_free, "stands_free");
        read(stands, "stands");
        read(walks_free, "walks_free");
        read(runs_free, "runs_free");
        read(runs_in_panic, "runs_in_panic");
        read(walks_in_danger, "walks_in_danger");
        read(walks_crouched_in_danger, "walks_crouched_in_danger");
        read(runs_in_danger, "runs_in_danger");
        read(runs_crouched_in_danger, "runs_crouched_in_danger");
    }
};
const Tuning::Table<TurnsData> g_way_turns{"engine_stalker_turns"};

struct TurnsToLookData
{
    float body, body_standing, body_in_panic, head, head_in_danger;

    void Read(const Tuning::Section& in)
    {
        in(body, "body");
        in(body_standing, "body_standing");
        in(body_in_panic, "body_in_panic");
        in(head, "head");
        in(head_in_danger, "head_in_danger");
        for (float* const turn : {&body, &body_standing, &body_in_panic, &head, &head_in_danger})
            *turn = deg2rad(*turn);
    }
};
const Tuning::Table<TurnsToLookData> g_turns_to_look{"engine_stalker_turns_to_look"};

struct WayData
{
    float rises_in_calm, falls_in_calm, pull_of_panic, pull_in_danger;
    float looks_for, looks_beyond;
    float slowest_step;
    float last_steps_for, left_alone_for, carried_off_by;
    float bends, turns_from, flees_off_way;
    float walks_bend, walks_bend_within;
    float on_way_within;

    void Read(const Tuning::Section& in)
    {
        in(rises_in_calm, "rises_in_calm", EPS);
        in(falls_in_calm, "falls_in_calm", EPS);
        in(pull_of_panic, "pull_of_panic", EPS);
        in(pull_in_danger, "pull_in_danger", 0.f);
        in(looks_for, "looks_for", 0.f);
        in(looks_beyond, "looks_beyond", EPS);
        in(slowest_step, "slowest_step", EPS);
        in(last_steps_for, "last_steps_for");
        in(left_alone_for, "left_alone_for", 0.f);
        in(carried_off_by, "carried_off_by");
        in(bends, "bends");
        in(turns_from, "turns_from");
        in(flees_off_way, "flees_off_way");
        in(walks_bend, "walks_bend");
        in(walks_bend_within, "walks_bend_within");
        in(on_way_within, "on_way_within");
        for (float* const angle : {&bends, &turns_from, &flees_off_way, &walks_bend})
            *angle = deg2rad(*angle);
    }
};
const Tuning::Table<WayData> g_way{"engine_stalker_way"};
} // namespace

class sight_manager_enable_guard : private Noncopyable
{
    CSightManager& m_manager;
    bool m_value;

public:
    inline sight_manager_enable_guard(CSightManager& manager, bool const value) : m_manager(manager), m_value(value) {}
    inline void enable(bool const value) { m_value = value; }
    inline bool enable() const { return (m_value); }
    inline ~sight_manager_enable_guard()
    {
        if (m_manager.enabled() == m_value)
            return;

        m_manager.enable(m_value);
    }
}; // struct sight_manager_enable_guard

stalker_movement_manager_base::stalker_movement_manager_base(CAI_Stalker* object)
    : inherited(object)
{
    VERIFY(object);
    m_object = object;
    m_velocities = nullptr;
}

stalker_movement_manager_base::~stalker_movement_manager_base() {}
void stalker_movement_manager_base::Load(LPCSTR section) { inherited::Load(section); }
void stalker_movement_manager_base::reload(LPCSTR section)
{
    inherited::reload(section);
    m_velocities = &stalker_velocity_holder().collection(pSettings->r_string(section, "movement_speeds"));
    init_velocity_masks();
}

void stalker_movement_manager_base::init_velocity_masks()
{
    const auto add = [this](const int mask, const float linear, const Fvector2& turns) {
        add_velocity(mask, linear, turns.x, turns.y);
    };

    add(eVelocityStandingFreeStand, 0.f, g_way_turns->stands_free);
    add(eVelocityStandingPanicStand, 0.f, g_way_turns->stands);
    add(eVelocityStandingDangerStand, 0.f, g_way_turns->stands);

    add(eVelocityStandingFreeCrouch, 0.f, g_way_turns->stands);
    add(eVelocityStandingPanicCrouch, 0.f, g_way_turns->stands);
    add(eVelocityStandingDangerCrouch, 0.f, g_way_turns->stands);

    add(eVelocityWalkFreePositive,
        m_velocities->velocity(eMentalStateFree, eBodyStateStand, eMovementTypeWalk, eMovementDirectionForward),
        g_way_turns->walks_free);
    add(eVelocityRunFreePositive,
        m_velocities->velocity(eMentalStateFree, eBodyStateStand, eMovementTypeRun, eMovementDirectionForward),
        g_way_turns->runs_free);
    add(eVelocityWalkDangerStandPositive,
        m_velocities->velocity(eMentalStateDanger, eBodyStateStand, eMovementTypeWalk, eMovementDirectionForward),
        g_way_turns->walks_in_danger);
    add(eVelocityWalkDangerCrouchPositive,
        m_velocities->velocity(eMentalStateDanger, eBodyStateCrouch, eMovementTypeWalk, eMovementDirectionForward),
        g_way_turns->walks_crouched_in_danger);
    add(eVelocityRunDangerStandPositive,
        m_velocities->velocity(eMentalStateDanger, eBodyStateStand, eMovementTypeRun, eMovementDirectionForward),
        g_way_turns->runs_in_danger);
    add(eVelocityRunDangerCrouchPositive,
        m_velocities->velocity(eMentalStateDanger, eBodyStateCrouch, eMovementTypeRun, eMovementDirectionForward),
        g_way_turns->runs_crouched_in_danger);
    add(eVelocityRunPanicStandPositive,
        m_velocities->velocity(eMentalStatePanic, eBodyStateStand, eMovementTypeRun, eMovementDirectionForward),
        g_way_turns->runs_in_panic);

    add(eVelocityWalkDangerStandNegative,
        m_velocities->velocity(eMentalStateDanger, eBodyStateStand, eMovementTypeWalk, eMovementDirectionForward),
        g_way_turns->walks_in_danger);
    add(eVelocityWalkDangerCrouchNegative,
        m_velocities->velocity(eMentalStateDanger, eBodyStateCrouch, eMovementTypeWalk, eMovementDirectionForward),
        g_way_turns->walks_crouched_in_danger);
    add(eVelocityRunDangerStandNegative,
        m_velocities->velocity(eMentalStateDanger, eBodyStateStand, eMovementTypeRun, eMovementDirectionForward),
        g_way_turns->runs_in_danger);
    add(eVelocityRunDangerCrouchNegative,
        m_velocities->velocity(eMentalStateDanger, eBodyStateCrouch, eMovementTypeRun, eMovementDirectionForward),
        g_way_turns->runs_crouched_in_danger);
}

void stalker_movement_manager_base::reinit()
{
    inherited::reinit();

    m_body.speed = g_turns_to_look->body;
    m_danger_head_speed = g_turns_to_look->head_in_danger;
    m_head.speed = m_danger_head_speed;

    m_current.~stalker_movement_params();
    new (&m_current) stalker_movement_params();

    m_target.~stalker_movement_params();
    new (&m_target) stalker_movement_params();

    VERIFY(m_current.equal_to_target(m_target));

    m_last_turn_index = u32(-1);

    forget_way();
    m_direction_share = 1.f;
    m_script_leads = false;
}

IC void stalker_movement_manager_base::setup_head_speed(stalker_movement_params& movement_params)
{
    if (movement_params.m_mental_state == eMentalStateFree)
    {
        if (object().sight().enabled())
            m_head.speed = g_turns_to_look->head;
    }
    else
        m_head.speed = m_danger_head_speed;
}

void stalker_movement_manager_base::add_velocity(int mask, float linear, float compute_angular, float angular)
{
    detail().add_velocity(mask, CDetailPathManager::STravelParams(linear, compute_angular, angular));
}

IC float stalker_movement_manager_base::path_direction_angle()
{
    if (!path().empty() && (path().size() > detail().curr_travel_point_index() + 1))
    {
        Fvector t;
        t.sub(path()[detail().curr_travel_point_index() + 1].position,
            path()[detail().curr_travel_point_index()].position);
        float y, p;
        t.getHP(y, p);
        return (angle_difference(-y, m_body.current.yaw));
    }
    return (0.f);
}

void stalker_movement_manager_base::set_desired_position(const Fvector* position)
{
    VERIFY2(!position || accessible(*position) || show_restrictions(&restrictions()), object().cName().c_str());
    m_target.desired_position(position);
}

IC void stalker_movement_manager_base::setup_body_orientation()
{
    if (path().empty())
        return;

    if (path().size() <= detail().curr_travel_point_index() + 1)
        return;

    Fvector temp;
    temp.sub(
        path()[detail().curr_travel_point_index() + 1].position, path()[detail().curr_travel_point_index()].position);
    float y, p;
    temp.getHP(y, p);
    m_body.target.yaw = -y;
    m_head.target.yaw = -y;
    m_head.speed = m_body.speed;
}

bool stalker_movement_manager_base::script_control()
{
    m_script_leads = false;
    if (!object().GetScriptControl())
        return (false);

    if (!object().GetCurrentAction())
        return (false);

    if (fis_zero(object().GetCurrentAction()->m_tMovementAction.m_fSpeed))
        return (false);

    object().m_fCurSpeed = object().GetCurrentAction()->m_tMovementAction.m_fSpeed;
    set_desirable_speed(object().m_fCurSpeed);
    m_script_leads = true;
    return (true);
}

void stalker_movement_manager_base::setup_movement_params(stalker_movement_params& movement_params)
{
    inherited::set_path_type(path_type());
    switch (movement_params.m_path_type)
    {
    case MovementManager::ePathTypeGamePath:
    case MovementManager::ePathTypePatrolPath:
    {
        set_desired_position(nullptr);
        break;
    }
    default: break;
    }

    detail().set_path_type(movement_params.m_detail_path_type);

    if (movement_params.desired_position())
    {
        if (!restrictions().accessible(*movement_params.desired_position()))
        {
            Fvector temp;
            level_path().set_dest_vertex(restrictions().accessible_nearest(*movement_params.desired_position(), temp));
            detail().set_dest_position(temp);
        }
        else
            detail().set_dest_position(*movement_params.desired_position());
    }
    else
    {
        if ((movement_params.m_path_type != MovementManager::ePathTypePatrolPath) &&
            (movement_params.m_path_type != MovementManager::ePathTypeGamePath) &&
            (movement_params.m_path_type != MovementManager::ePathTypeNoPath))
        {
            // vertex_position() is begin() + id behind a dead VERIFY: an invalid dest
            // vertex read garbage that poisoned restrictors and the detail path
            const u32 dest_vertex = level_path().dest_vertex_id();
            if (!ai().level_graph().valid_vertex_id(dest_vertex))
            {
                static u32 hits = 0;
                ++hits;
                if (hits <= 5 || (hits % 200) == 0)
                    Msg("! Movement [%s]: dest vertex %u is invalid - target kept (case %u)",
                        object().cName().c_str(), dest_vertex, hits);
            }
            else if (!restrictions().accessible(dest_vertex))
            {
                Fvector temp;
                level_path().set_dest_vertex(
                    restrictions().accessible_nearest(ai().level_graph().vertex_position(dest_vertex), temp));
                detail().set_dest_position(temp);
            }
            else
            {
                [[maybe_unused]] u32 vertex_id = dest_vertex;
                Fvector vertex_position = ai().level_graph().vertex_position(dest_vertex);
                VERIFY2(restrictions().accessible(vertex_position) || show_restrictions(&restrictions()),
                    make_string("vertex_id[%d],position[%f][%f][%f],object[%s]", vertex_id, VPUSH(vertex_position),
                        object().cName().c_str()));
                detail().set_dest_position(vertex_position);
            }
        }
    }

    if (movement_params.desired_direction())
    {
        detail().set_dest_direction(*desired_direction());
        detail().set_use_dest_orientation(true);
    }
    else
        detail().set_use_dest_orientation(false);
}

void stalker_movement_manager_base::setup_velocities(stalker_movement_params& movement_params)
{
    // setup desirable velocities mask
    // if we want to stand, do not setup velocity to prevent path rebuilding

    int velocity_mask = eVelocityPositiveVelocity;

    // setup body state
    switch (movement_params.m_body_state)
    {
    case eBodyStateCrouch:
    {
        velocity_mask |= eVelocityCrouch;
        break;
    }
    case eBodyStateStand:
    {
        velocity_mask |= eVelocityStand;
        break;
    }
    default: NODEFAULT;
    }

    // setup mental state
    switch (movement_params.m_mental_state)
    {
    case eMentalStateDanger:
    {
        velocity_mask |= eVelocityDanger;
        break;
    }
    case eMentalStateFree:
    {
        velocity_mask |= eVelocityFree;
        break;
    }
    case eMentalStatePanic:
    {
        velocity_mask |= eVelocityPanic;
        break;
    }
    }

    // setup_movement_type
    switch (movement_params.m_movement_type)
    {
    case eMovementTypeWalk:
    {
        velocity_mask |= eVelocityWalk;
        break;
    }
    case eMovementTypeRun:
    {
        velocity_mask |= eVelocityRun;
        break;
    }
    default:
    {
        velocity_mask |= eVelocityStanding;
        velocity_mask &= u32(-1) ^ (eVelocityNegativeVelocity | eVelocityPositiveVelocity);
    }
    }

    // setup all the possible velocities
    if (velocity_mask & eVelocityDanger)
    {
        detail().set_desirable_mask(velocity_mask);
        detail().set_velocity_mask(velocity_mask | eVelocityStanding);
    }
    else
    {
        detail().set_try_min_time(true);
        detail().set_desirable_mask(velocity_mask | eVelocityStanding);
        detail().set_velocity_mask(velocity_mask | eVelocityWalk | eVelocityStanding);
    }
}

void stalker_movement_manager_base::parse_velocity_mask(stalker_movement_params& movement_params)
{
    if (path().empty() || (detail().curr_travel_point_index() != m_last_turn_index))
        m_last_turn_index = u32(-1);

    sight_manager_enable_guard guard(object().sight(), true);

    if ((movement_params.m_movement_type == eMovementTypeStand) || path().empty() ||
        (path().size() <= detail().curr_travel_point_index()) || path_completed() || !actual())
    {
        object().m_fCurSpeed = 0;
        m_direction_share = 1.f;
        if (movement_params.m_mental_state != eMentalStateDanger)
            m_body.speed = g_turns_to_look->body_standing;
        else
            m_body.speed = g_turns_to_look->body;
        set_desirable_speed(object().m_fCurSpeed);
        setup_head_speed(movement_params);
        movement_params.m_movement_type = eMovementTypeStand;
        return;
    }

    DetailPathManager::STravelPathPoint point = path()[detail().curr_travel_point_index()];
    CDetailPathManager::STravelParams current_velocity = detail().velocity(point.velocity);

    if (fis_zero(current_velocity.linear_velocity))
    {
        if (movement_params.m_mental_state == eMentalStateFree)
        {
            setup_body_orientation();
            guard.enable(false);
            //			Msg						("%d FALSE",Device.dwTimeGlobal);
        }
        if ((movement_params.m_mental_state != eMentalStateFree) ||
            //				(object().sight().current_action().sight_type() != SightManager::eSightTypePathDirection) ||
            fis_zero(path_direction_angle(), EPS_L) || (m_last_turn_index == detail().curr_travel_point_index()))
        {
            m_last_turn_index = detail().curr_travel_point_index();
            guard.enable(true);
            //			Msg						("%d TRUE",Device.dwTimeGlobal);
            if (detail().curr_travel_point_index() + 1 < path().size())
            {
                point = path()[detail().curr_travel_point_index() + 1];
                current_velocity = detail().velocity(point.velocity);
            }
        }
    }
    else
    {
        if (movement_params.m_mental_state != eMentalStateDanger)
        {
            if (movement_params.m_mental_state == eMentalStatePanic)
            {
                if (!fis_zero(path_direction_angle(), g_way->flees_off_way))
                {
                    u32 temp = u32(-1);
                    temp ^= eVelocityFree;
                    temp ^= eVelocityDanger;
                    temp ^= eVelocityPanic;
                    point.velocity &= temp;
                    point.velocity |= eVelocityDanger;
                    current_velocity = detail().velocity(point.velocity);
                }
            }
            else
            {
                CDetailPathManager::STravelParams const& path_velocity =
                    detail().velocity(path()[detail().curr_travel_point_index()].velocity);
                if (!fis_zero(path_direction_angle(), path_velocity.real_angular_velocity))
                {
                    setup_body_orientation();
                    guard.enable(false);
                    current_velocity = path_velocity;
                    current_velocity.linear_velocity = 0.f;
                    current_velocity.real_angular_velocity = g_turns_to_look->body_in_panic;
                }
                else
                    guard.enable(true);
            }
        }
    }

    object().m_fCurSpeed = current_velocity.linear_velocity * m_direction_share;
    m_body.speed = current_velocity.real_angular_velocity;
    set_desirable_speed(object().m_fCurSpeed);

    switch (point.velocity & eVelocityBodyState)
    {
    case eVelocityStand:
    {
        movement_params.m_body_state = eBodyStateStand;
        break;
    }
    case eVelocityCrouch:
    {
        movement_params.m_body_state = eBodyStateCrouch;
        break;
    }
    default: NODEFAULT;
    }

    switch (point.velocity & eVelocityMentalState)
    {
    case eVelocityFree: {
        movement_params.m_mental_state = eMentalStateFree;
        break;
    }
    case eVelocityDanger:
    {
        movement_params.m_mental_state = eMentalStateDanger;
        break;
    }
    case eVelocityPanic:
    {
        movement_params.m_mental_state = eMentalStatePanic;
        break;
    }
    default: NODEFAULT;
    }

    VERIFY2((movement_params.m_mental_state != eMentalStateFree) || movement_params.m_body_state != eBodyStateCrouch,
        object().cName().c_str());

    switch (point.velocity & eVelocityMovementType)
    {
    case eVelocityStanding:
    {
        movement_params.m_movement_type = eMovementTypeStand;
        break;
    }
    case eVelocityWalk:
    {
        movement_params.m_movement_type = eMovementTypeWalk;
        break;
    }
    case eVelocityRun:
    {
        movement_params.m_movement_type = eMovementTypeRun;
        break;
    }
    default: NODEFAULT;
    }

    setup_head_speed(movement_params);
}

void stalker_movement_manager_base::set_nearest_accessible_position()
{
    set_nearest_accessible_position(object().Position(), object().ai_location().level_vertex_id());
}

void stalker_movement_manager_base::set_nearest_accessible_position(Fvector desired_position, u32 level_vertex_id)
{
    if (!ai().level_graph().inside(level_vertex_id, desired_position))
        desired_position = ai().level_graph().vertex_position(level_vertex_id);
    else
        desired_position.y = ai().level_graph().vertex_plane_y(level_vertex_id, desired_position.x, desired_position.z);

    if (!restrictions().accessible(desired_position))
    {
        level_vertex_id = restrictions().accessible_nearest(Fvector().set(desired_position), desired_position);
        VERIFY(restrictions().accessible(level_vertex_id));
        VERIFY(restrictions().accessible(desired_position));
    }
    else
    {
        if (!restrictions().accessible(level_vertex_id))
        {
            level_vertex_id = restrictions().accessible_nearest(
                ai().level_graph().vertex_position(level_vertex_id), desired_position);
            VERIFY(restrictions().accessible(level_vertex_id));
            VERIFY(restrictions().accessible(desired_position));
        }
    }

    VERIFY(ai().level_graph().inside(level_vertex_id, desired_position));

    VERIFY2(restrictions().accessible(level_vertex_id) || show_restrictions(&restrictions()), object().cName().c_str());
    set_level_dest_vertex(level_vertex_id);

    VERIFY2(restrictions().accessible(desired_position) || show_restrictions(&restrictions()), object().cName().c_str());
    set_desired_position(&desired_position);
}

void stalker_movement_manager_base::update(u32 time_delta)
{
    VERIFY((m_target.m_mental_state != eMentalStateFree) || (m_target.m_body_state != eBodyStateCrouch));

    if (!enabled())
        return;

    m_current = m_target;
    update(m_current);
}

void stalker_movement_manager_base::update(stalker_movement_params& movement_params)
{
    if (m_force_update || (movement_type() != eMovementTypeStand))
        setup_movement_params(movement_params);

    if (script_control())
        return;

    if (m_force_update || (movement_type() != eMovementTypeStand))
        setup_velocities(movement_params);

    if (m_force_update || (movement_type() != eMovementTypeStand))
        update_path();

    parse_velocity_mask(movement_params);

    check_for_bad_path(movement_params);
}

void stalker_movement_manager_base::on_travel_point_change(const u32& previous_travel_point_index)
{
    inherited::on_travel_point_change(previous_travel_point_index);
}

void stalker_movement_manager_base::on_restrictions_change()
{
    inherited::on_restrictions_change();
    if (m_current.desired_position() && !restrictions().accessible(!m_current.desired_position()))
        set_nearest_accessible_position();
}

float stalker_movement_manager_base::speed(const EMovementDirection& movement_direction)
{
    VERIFY(gait_type() != eMovementTypeStand);

    return (m_velocities->velocity(mental_state(), body_state(), gait_type(), movement_direction));
}

void stalker_movement_manager_base::setup_speed_from_animation(const float& speed)
{
    if (m_runs_out)
        return;

    const float forward = this->speed(eMovementDirectionForward);
    m_direction_share = forward > EPS_L ? speed / forward : 1.f;
    set_desirable_speed(object().m_fCurSpeed = speed);
}

MonsterSpace::EMovementType stalker_movement_manager_base::gait_type() const
{
    return m_runs_out && movement_type() == eMovementTypeStand ? m_went_by : movement_type();
}

std::optional<float> stalker_movement_manager_base::seconds_to_stop() const
{
    if (!m_runs_out && (!m_ahead.ends || m_way.speed < g_way->slowest_step))
        return {};
    const float seconds = m_runs_out ?
        m_way.speed / m_pull.falls :
        footwork::seconds_to_stop(m_ahead.length() - m_way.along, m_way.speed, m_pull.falls);
    return seconds < g_way->last_steps_for ? std::optional<float>(seconds) : std::nullopt;
}

// Of the stretch that begins at the point. Where it says zero he turns first, and goes at the speed of the next one.
float stalker_movement_manager_base::speed_from(const u32 point) const
{
    const xr_vector<CTravelPathPoint>& line = path();
    for (u32 i = point; i < std::min(point + 2, u32(line.size())); ++i)
    {
        if (line[i].velocity == u32(-1))
            continue;
        if (const float speed = _abs(detail().velocity(line[i].velocity).linear_velocity); !fis_zero(speed))
            return speed;
    }
    return 0.f;
}

// Between the stretch that leads to the point and the one from there.
float stalker_movement_manager_base::bend_at(const u32 point) const
{
    const xr_vector<CTravelPathPoint>& line = path();
    if (!point || point + 1 >= line.size())
        return 0.f;
    Fvector to = Fvector().sub(line[point].position, line[point - 1].position);
    Fvector from = Fvector().sub(line[point + 1].position, line[point].position);
    to.y = from.y = 0.f;
    if (to.square_magnitude() < EPS_L || from.square_magnitude() < EPS_L)
        return 0.f;
    return angle_difference(to.getH(), from.getH());
}

// In calm he turns on the spot to a stretch whose point has no speed (parse_velocity_mask), and only then goes along it.
bool stalker_movement_manager_base::turns_first()
{
    const u32 point = detail().curr_travel_point_index();
    if (mental_state() != eMentalStateFree || point == m_last_turn_index || path()[point].velocity == u32(-1))
        return false;
    return fis_zero(detail().velocity(path()[point].velocity).linear_velocity) && !fis_zero(path_direction_angle(), EPS_L);
}

way::Pull stalker_movement_manager_base::pull(const float speed) const
{
    switch (mental_state())
    {
    case eMentalStateFree: return {g_way->rises_in_calm, g_way->falls_in_calm};
    case eMentalStatePanic: return {g_way->pull_of_panic, g_way->pull_of_panic};
    default:
    {
        const float pull = g_way->pull_in_danger * speed;
        return {std::max(g_way->rises_in_calm, pull), std::max(g_way->falls_in_calm, pull)};
    }
    }
}

void stalker_movement_manager_base::look_ahead(const float wanted)
{
    m_ahead = {};
    const xr_vector<CTravelPathPoint>& line = path();
    const Fvector& here = object().Position();
    u32 point = detail().curr_travel_point_index();
    Nav::advance(line, here, point, 0.f); // over what the body stands beyond

    const float fastest = std::max(wanted, m_way.speed);
    const float horizon =
        fastest * g_way->looks_for + fastest * fastest / (2.f * m_pull.falls) + g_way->looks_beyond;
    const float apart = horizon / float(way::Ahead::most_points - 2);
    // He goes otherwise than the path says: sideways, or slower before a sharp corner.
    const float by_path = speed_from(point), share = by_path > EPS_L ? wanted / by_path : 1.f;
    const u32 last = u32(line.size()) - 1;

    float along = 0.f, speed = wanted;
    const auto add = [&](const Fvector& place) { m_ahead.points[m_ahead.count++] = {place, along, speed}; };
    add(here);
    const Fvector* before = &here;
    for (u32 i = std::min(point + 1, last); i <= last; ++i)
    {
        const Fvector& place = line[i].position;
        along += before->distance_to(place);
        before = &place;

        const float bend = bend_at(i);
        const bool stops = bend > g_way->turns_from && mental_state() == eMentalStateFree &&
            line[i].velocity != u32(-1) &&
            fis_zero(detail().velocity(line[i].velocity).linear_velocity);
        const bool ends = stops || i == last;
        const bool enough = along > horizon || m_ahead.count + 1 == way::Ahead::most_points;
        float next = speed;
        if (wanted > 0.f && !ends)
        {
            if (const float there = speed_from(i) * share; there > 0.f)
                next = there;
        }
        if (!ends && !enough && fsimilar(next, speed, 0.01f) && bend < g_way->bends && along - m_ahead.length() < apart)
            continue;

        speed = next;
        add(place);
        if (ends)
            m_ahead.ends = wanted > 0.f && (stops || !(detail().state_patrol_path() || link_ahead()));
        if (ends || enough)
            return;
    }
}

void stalker_movement_manager_base::forget_way()
{
    m_ahead = {};
    m_way = {};
    m_heading = {};
    m_runs_out = false;
}

Fvector stalker_movement_manager_base::go(GroundDrive& drive, const float seconds)
{
    // A script that sets the speed, a scene and a smart cover have it at once, as they say it.
    const bool led = m_script_leads || m_current.cover() || object().animation_movement_controlled() ||
        object().animation().global_selector();
    const bool has_way = enabled() && !path().empty() && detail().curr_travel_point_index() + 1 < path().size();
    if (led || crosses() || !has_way)
    {
        forget_way();
        // Who comes down from a link goes on as fast as it has led him, and so does who a script lets go.
        if (crosses() || m_script_leads)
            m_way.speed = old_desirable_speed();
        m_left_at = object().Position();
        m_left_when = Device.dwTimeGlobal;
        return drive.follow(seconds);
    }
    if (seconds < EPS)
        return object().Position();

    if (Device.dwTimeGlobal > m_left_when + u32(1000.f * g_way->left_alone_for) ||
        object().Position().distance_to_sqr(m_left_at) > _sqr(g_way->carried_off_by))
        forget_way();

    const float wanted = old_desirable_speed();
    const bool goes = actual() && !fis_zero(wanted) && !turns_first();
    m_left_when = Device.dwTimeGlobal;
    if (goes || m_way.speed >= g_way->slowest_step)
    {
        m_pull = pull(std::max(wanted, m_way.speed));
        look_ahead(goes ? wanted : 0.f);

        // Who turns back stops first.
        const Fvector heading = way::direction_at(m_ahead, 0.f);
        if (const float same = heading.dotproduct(m_heading); same < 0.f)
            m_way.speed *= std::max(1.f + same, 0.f);
        m_heading = heading;

        m_way = way::advance(m_ahead, {0.f, m_way.speed}, m_pull, seconds);
    }
    if (!goes && m_way.speed < g_way->slowest_step)
    {
        forget_way();
        return m_left_at = stand_on_path(drive, seconds);
    }
    m_runs_out = !goes;
    if (goes && movement_type() != eMovementTypeStand)
        m_went_by = movement_type();

    // A point is passed only by who goes beyond it.
    float metres = std::max(m_way.along, g_way->slowest_step * seconds);
    if (const float whole = m_ahead.length(); metres > whole - EPS_L)
        metres = whole + EPS_L;

    const bool was_actual = std::exchange(m_path_actuality, true);
    set_desirable_speed(metres / seconds);
    m_left_at = drive.follow(seconds);
    set_desirable_speed(wanted);
    m_path_actuality = m_path_actuality && was_actual;
    return m_left_at;
}

void stalker_movement_manager_base::on_build_path()
{
    m_object_on_the_way = false;
}

bool stalker_movement_manager_base::is_object_on_the_way(const CGameObject* object, const float& distance)
{
    update_object_on_the_way(object, distance);
    return (m_object_on_the_way);
}

IC float distance_to_line(const Fvector& p0, const Fvector& p1, const Fvector& p2)
{
    if (p0.similar(p2))
        return (0.f);

    if (p1.similar(p2))
        return (0.f);

    Fvector p0p2 = Fvector().sub(p2, p0);
    float p0p2_magnitude = p0p2.magnitude();
    if (p0.similar(p1))
        return (p0p2_magnitude);

    p0p2.normalize();

    Fvector p0p1 = Fvector().sub(p1, p0);
    p0p1.normalize();

    float cos_alpha = p0p2.dotproduct(p0p1);
    if (cos_alpha < 0.f)
        return (p0p2_magnitude);

    Fvector p1p2 = Fvector().sub(p2, p1);
    Fvector p1p0 = Fvector(p0p1).invert();
    if (p1p2.dotproduct(p1p0) < 0.f)
        return (p1p2.magnitude());

    float sin_alpha = _sqrt(1.f - _sqr(cos_alpha));
    return (p0p2_magnitude * sin_alpha);
}

void stalker_movement_manager_base::update_object_on_the_way(const CGameObject* object, const float& distance)
{
    if (!actual())
        return;

    if (path().empty())
        return;

    if (detail().curr_travel_point_index() >= detail().path().size() - 1)
        return;

    m_object_on_the_way = false;

    Fvector position = object->Position();
    float current_distance = 0.f;
    xr_vector<STravelPathPoint>::const_iterator I = detail().path().begin() + detail().curr_travel_point_index() + 1;
    xr_vector<STravelPathPoint>::const_iterator E = detail().path().end();
    for (; I != E; ++I)
    {
        if (distance_to_line((*(I - 1)).position, (*I).position, position) < g_way->on_way_within)
        {
            m_object_on_the_way = true;
            return;
        }

        current_distance += (*(I - 1)).position.distance_to((*I).position);
        if (current_distance > distance)
            return;
    }
}

void stalker_movement_manager_base::force_update(const bool& force_update) { m_force_update = force_update; }
void stalker_movement_manager_base::check_for_bad_path(stalker_movement_params& movement_params)
{
    if (movement_params.m_movement_type != eMovementTypeRun)
        return;

    if (movement_params.m_mental_state != eMentalStateDanger)
        return;

    if (detail().completed(object().Position(), !detail().state_patrol_path()))
        return;

    using PATH = xr_vector<STravelPathPoint>;
    const PATH& path = detail().path();

    u32 point_count = u32(path.size());
    u32 point_index = detail().curr_travel_point_index();
    if (point_index + 2 >= point_count)
        return;

    float distance = path[point_index + 1].position.distance_to(object().Position());
    Fvector current_direction = Fvector().sub(path[point_index + 1].position, path[point_index].position);
    Fvector next_direction;
    if (current_direction.magnitude() >= EPS_L)
        current_direction.normalize();
    else
        current_direction.set(0.f, 0.f, 1.f);

    PATH::const_iterator E = path.end();
    PATH::const_iterator I = path.begin() + point_index + 1;
    VERIFY(I != E);
    PATH::const_iterator J = I + 1;
    VERIFY(J != E);
    for (; J != E; ++I, ++J)
    {
        next_direction = Fvector().sub((*J).position, (*I).position);
        float magnitude = next_direction.magnitude();
        distance += magnitude;
        //. how can it be?
        if (magnitude < EPS_L)
            continue;

        next_direction.normalize();
        float cos_angle = current_direction.dotproduct(next_direction);
        float angle = acosf(cos_angle);
        if (angle > g_way->walks_bend)
        {
            movement_params.m_movement_type = eMovementTypeWalk;
            return;
        }

        if (distance >= g_way->walks_bend_within)
            return;
    }
}

void stalker_movement_manager_base::set_level_dest_vertex(u32 const& level_vertex_id)
{
    inherited::set_level_dest_vertex(level_vertex_id);
    m_target.cover_id("");
}
