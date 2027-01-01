////////////////////////////////////////////////////////////////////////////
//	Created		: 23.06.2009
//	Author		: Dmitriy Iassenev
//	Copyright (C) GSC Game World - 2009
////////////////////////////////////////////////////////////////////////////

#include "StdAfx.h"
#include "creature/doors_manager.h"
#include "object/PhysicObject.h"
#include "creature/doors_door.h"
#include "creature/doors_actor.h"
#include "object/PhysicsShellHolder.h"

using doors::actor;
using doors::manager;
using doors::door;

manager::manager(Fbox const& bounding_box) : m_doors(bounding_box, 2.f) {}
manager::~manager()
{
    VERIFY2(m_doors.empty() && m_uncommon_doors.empty(),
        make_string("there are %zu still registered doors", m_doors.size() + m_uncommon_doors.size()));
}

void manager::add(door& door)
{
    if (door.is_common())
        m_doors.insert(&door);
    else
        m_uncommon_doors.push_back(&door);
}

void manager::remove(door& door)
{
    if (!std::erase(m_uncommon_doors, &door))
        m_doors.remove(&door);
}

door* manager::register_door(CPhysicObject& object)
{
    door* const result = xr_new<door>(object);
    // A script may register the object while it is spawned, before it has any physics.
    if (object.PPhysicsShell())
        result->measure();
    add(*result);
    return result;
}

void manager::unregister_door(door*& door)
{
    remove(*door);
    xr_delete(door);
}

void manager::on_door_is_built(door& door)
{
    remove(door);
    door.measure();
    add(door);
}

bool manager::actualize_doors_state(actor& actor, float const average_speed)
{
    Fvector const& position = actor.get_position();
    m_doors.nearest(position, average_speed * g_habits->common_open_time + g_habits->common_reach, m_nearest_doors);
    m_nearest_doors.insert(m_nearest_doors.end(), m_uncommon_doors.begin(), m_uncommon_doors.end());
    std::erase_if(m_nearest_doors, [&](door const* const door) {
        return door->position().distance_to_xz_sqr(position) > _sqr(door->notice_distance(average_speed));
    });
    if (m_nearest_doors.empty() && !actor.need_update())
        return true;

    return actor.update_doors(m_nearest_doors, average_speed);
}

void manager::on_door_is(door_state const state, door& door)
{
    // It has just gone its way: how long that takes is known now.
    remove(door);
    add(door);
    door.on_change_state(state);
}

void manager::on_door_is_open(door* door) { on_door_is(door_state_open, *door); }
void manager::on_door_is_closed(door* door) { on_door_is(door_state_closed, *door); }
bool manager::is_door_locked(door const* door) const
{
    return door->is_locked(doors::door_state_open) || door->is_locked(doors::door_state_closed);
}

void manager::lock_door(door* const door) { door->lock(); }
void manager::unlock_door(door* const door) { door->unlock(); }
bool manager::is_door_blocked(door const* const door) const
{
    return door->is_blocked(door_state_open) || door->is_blocked(door_state_closed);
}
