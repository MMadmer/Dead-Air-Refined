////////////////////////////////////////////////////////////////////////////
//	Created		: 24.06.2009
//	Author		: Dmitriy Iassenev
//	Copyright (C) GSC Game World - 2009
////////////////////////////////////////////////////////////////////////////

#include "StdAfx.h"
#include "doors_actor.h"
#include "doors_door.h"
#include "Common/world/Mover.h"
#include "ai/stalker/ai_stalker.h"
#include "stalker_movement_manager_smart_cover.h"
#include "debug_renderer.h"
#include "script_game_object.h" //Alundaio

using doors::actor;
using doors::door;
using doors::doors_type;
using doors::door_state;

namespace
{
// Through a narrow doorway a person goes past the open leaf as close as it takes: only a leaf that stands across the way
// is in it. A door is let go when the whole body is clear of it.
constexpr float body_that_comes = 0.1f;
constexpr float body_that_leaves = 0.3f;
constexpr float half_way = 0.5f;
} // namespace

actor::actor(CAI_Stalker const& object) : m_object(object) {}
actor::~actor()
{
    // Set before the doors hear about it: they unregister us, but the script use callback must
    // not fire for a stalker that is being destroyed - see door::change_state.
    m_destroying = true;

    revert_states(m_open_doors, door_state_closed);
    revert_states(m_closed_doors, door_state_open);
}

static void on_door_destroy(doors_type& doors, door& door)
{
    doors_type::iterator const found = std::find(doors.begin(), doors.end(), &door);
    if (found != doors.end())
        doors.erase(found);
}

void actor::on_door_destroy(door& door)
{
    ::on_door_destroy(m_open_doors, door);
    ::on_door_destroy(m_closed_doors, door);
}

pcstr actor::get_name() const { return m_object.cName().c_str(); }
void actor::revert_states(doors_type& doors, door_state const state)
{
    doors_type::const_iterator i = doors.begin();
    doors_type::const_iterator const e = doors.end();
    for (; i != e; ++i)
    {
        (*i)->change_state(this, state);
#ifdef DEBUG
        VERIFY(!(*i)->check_initiator(this));
#endif // #ifdef DEBUG
    }

    doors.clear();
}

//Alundaio: add the ability to get lua game object
CScriptGameObject* actor::lua_game_object() const
{
    return m_object.lua_game_object();
}
//Alundaio: END

Fvector const& actor::get_position() const { return m_object.Position(); }
bool actor::need_update() const { return !m_open_doors.empty() || !m_closed_doors.empty(); }

bool actor::goes_into(door const& door, float const phase, float const max_distance, float const body) const
{
    Mover const* const mover = door.mover();
    return mover && m_object.movement().is_going_into(*mover, phase, max_distance, body);
}

void actor::process_doors(float const average_speed, doors_type& processed_doors, temp_doors_type const& new_doors,
    door_state const start_state, door_state const stop_state)
{
    std::erase_if(processed_doors, [&](door* const door) {
        if (door->is_locked(stop_state))
            return false;

        float const danger_distance = average_speed * door->open_time();
        for (float const phase : {door::phase(door_state_open), door::phase(door_state_closed), half_way})
            if (goes_into(*door, phase, danger_distance, body_that_leaves))
                return false;

        door->change_state(this, stop_state);
        return true;
    });

    temp_doors_type::const_iterator i = new_doors.begin();
    temp_doors_type::const_iterator const e = new_doors.end();
    for (; i != e; ++i)
        (*i)->change_state(this, start_state);

    u32 const processed_count = processed_doors.size();
    processed_doors.insert(processed_doors.end(), new_doors.begin(), new_doors.end());
    std::inplace_merge(processed_doors.begin(), processed_doors.begin() + processed_count, processed_doors.end());
}

#ifdef DEBUG
BOOL g_debug_doors = 1;
#endif // #ifdef DEBUG

bool actor::add_new_door(float const average_speed, door* const door, doors_type const& processed_doors,
    doors_type& locked_doors, temp_doors_type& new_doors, door_state const state)
{
    if (door->is_locked(state))
    {
#ifdef DEBUG
        if (g_debug_doors)
            Msg("actor[%s] is waiting for the locked door[%s]", get_name(), door->get_name());
#endif // #ifdef DEBUG
        return false;
    }

    if (door->is_blocked(state))
    {
        doors_type::iterator const i = std::find(locked_doors.begin(), locked_doors.end(), door);
        if (i == locked_doors.end())
        {
#ifdef DEBUG
            if (g_debug_doors)
                Msg("actor[%s] is waiting for the door[%s] blocked by %s", get_name(), door->get_name(),
                    door->get_initiators_ids().c_str());
#endif // #ifdef DEBUG
            return false;
        }

        VERIFY(std::find(processed_doors.begin(), processed_doors.end(), door) == processed_doors.end());
        locked_doors.erase(i);
        door->change_state(this, state);
        if (door->is_blocked(state))
        {
#ifdef DEBUG
            if (g_debug_doors)
                Msg("actor[%s] is waiting for the door[%s] blocked by %s", get_name(), door->get_name(),
                    door->get_initiators_ids().c_str());
#endif // #ifdef DEBUG
            return false;
        }
    }

    if (std::find(processed_doors.begin(), processed_doors.end(), door) != processed_doors.end())
        return true;

    float const danger_distance = average_speed * door->open_time();
    bool in_the_way = false;
    for (float const phase : {door::phase(door_state_open), door::phase(door_state_closed), half_way})
        in_the_way = in_the_way || goes_into(*door, phase, danger_distance, body_that_comes);
    if (!in_the_way)
        return true;

    new_doors.push_back(door);
    return true;
}

bool actor::update_doors(doors_type const& detected_doors, float const average_speed)
{

#ifdef DEBUG
    m_detected_doors = detected_doors;
#endif // #ifdef DEBUG

    u32 const detected_doors_count = detected_doors.size();
    temp_doors_type new_doors_to_open(
        xr_alloca(detected_doors_count * sizeof(doors_type::value_type)), detected_doors_count);
    temp_doors_type new_doors_to_close(
        xr_alloca(detected_doors_count * sizeof(doors_type::value_type)), detected_doors_count);

    for (door* const door : detected_doors)
    {
        float const check_distance = average_speed * door->open_time() + door->reach();
        bool const through_doorway = goes_into(*door, door::phase(door_state_closed), check_distance, body_that_comes);
        if (!through_doorway && !goes_into(*door, door::phase(door_state_open), check_distance, body_that_comes))
            continue;

        // Who goes through the doorway wants the door open, who only passes where its open leaf would stand wants it shut.
        bool const done = through_doorway ?
            add_new_door(average_speed, door, m_open_doors, m_closed_doors, new_doors_to_open, door_state_open) :
            add_new_door(average_speed, door, m_closed_doors, m_open_doors, new_doors_to_close, door_state_closed);
        if (!done)
            return false;
    }

    process_doors(average_speed, m_open_doors, new_doors_to_open, door_state_open, door_state_closed);
    process_doors(average_speed, m_closed_doors, new_doors_to_close, door_state_closed, door_state_open);

    return true;
}

#ifdef DEBUG
void actor::render() const
{
    CDebugRenderer& renderer = Level().debug_renderer();
    for (door const* const door : m_detected_doors)
    {
        Mover const* const mover = door->mover();
        for (size_t leaf = 0; mover && leaf < mover->leaves.size(); ++leaf)
        {
            for (door_state const state : {door_state_open, door_state_closed})
            {
                Fobb const box = mover->box(leaf, door::phase(state));
                Fmatrix form;
                box.xform_get(form);
                renderer.draw_obb(
                    form, box.m_halfsize, state == door_state_open ? color_xrgb(0, 255, 0) : color_xrgb(255, 0, 0));
            }
        }
    }
}
#endif // #ifdef DEBUG
