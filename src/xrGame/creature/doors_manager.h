////////////////////////////////////////////////////////////////////////////
//	Created		: 23.06.2009
//	Author		: Dmitriy Iassenev
//	Copyright (C) GSC Game World - 2009
////////////////////////////////////////////////////////////////////////////

#include "creature/doors.h"
#include "base/quadtree.h"

#ifndef DOORS_MANAGER_H_INCLUDED
#define DOORS_MANAGER_H_INCLUDED

#include "Common/Noncopyable.hpp"
#include "base/quadtree.h"
#include "creature/doors.h"

class CPhysicObject;

namespace doors
{
class actor;
class door;

class manager : private Noncopyable
{
public:
    manager(Fbox const& bounding_box);
    ~manager();
    door* register_door(CPhysicObject& object);
    void unregister_door(door*& door);
    // The object of the door has its physics, and with it its leaves.
    void on_door_is_built(door& door);
    void on_door_is_open(door* door);
    void on_door_is_closed(door* door);
    bool is_door_locked(door const* door) const;
    void lock_door(door* door);
    void unlock_door(door* door);
    bool is_door_blocked(door const* door) const;

public:
    bool actualize_doors_state(actor& npc, float average_speed);

private:
    friend class doors::actor;
    void open_door(door* door);
    void close_door(door* door);

private:
    using doors_tree_type = CQuadTree<door>;

    void on_door_is(door_state state, door& door);
    void add(door& door);
    void remove(door& door);

private:
    doors_tree_type m_doors; // the common ones, looked for by the place
    doors_type m_uncommon_doors; // the few wide or slow ones, asked one by one
    doors_type m_nearest_doors;
}; // class manager

} // namespace doors

#endif // #ifndef DOORS_MANAGER_H_INCLUDED
