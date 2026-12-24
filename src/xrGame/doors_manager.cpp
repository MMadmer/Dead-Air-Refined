////////////////////////////////////////////////////////////////////////////
//	Created		: 23.06.2009
//	Author		: Dmitriy Iassenev
//	Copyright (C) GSC Game World - 2009
////////////////////////////////////////////////////////////////////////////

#include "StdAfx.h"
#include "doors_manager.h"
#include "GameObject.h"
#include "doors_door.h"
#include "doors_actor.h"

using doors::actor;
using doors::manager;
using doors::door;

manager::manager(Fbox const& bounding_box) : m_doors(bounding_box, 2.f) {}
manager::~manager() { VERIFY2(m_doors.empty(), make_string("there are %d still registered doors", m_doors.size())); }
door* manager::register_door(CPhysicObject& object)
{
    door* const result = xr_new<door>(object);
    m_doors.insert(result);
    m_reach = std::max(m_reach, result->reach());
    return result;
}

void manager::unregister_door(door*& door)
{
    m_doors.remove(door);
    xr_delete(door);
}

bool manager::actualize_doors_state(actor& actor, float const average_speed)
{
    float const radius = average_speed * m_open_time + m_reach;
    m_doors.nearest(actor.get_position(), radius, m_nearest_doors);
    if (m_nearest_doors.empty() && !actor.need_update())
        return true;

    return actor.update_doors(m_nearest_doors, average_speed);
}

void manager::on_door_is(door_state const state, door& door)
{
    // It has just gone its way: how long that takes is known now.
    m_open_time = std::max(m_open_time, door.open_time());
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
