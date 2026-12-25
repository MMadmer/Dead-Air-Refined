////////////////////////////////////////////////////////////////////////////
//	Created		: 24.06.2009
//	Author		: Dmitriy Iassenev
//	Copyright (C) GSC Game World - 2009
////////////////////////////////////////////////////////////////////////////

#include "doors.h"
#include "xrCore/Memory/Scratch.h"
#include "xrEngine/Feel_Touch.h"

namespace doors { class door; }

#ifndef DOORS_ACTOR_H_INCLUDED
#define DOORS_ACTOR_H_INCLUDED

#include "Common/Noncopyable.hpp"
#include "xrCore/Memory/Scratch.h"
#include "doors.h"

class CCustomMonster;
class CScriptGameObject; //Alundaio: Needed for return type

namespace doors
{
class actor : private Noncopyable
{
public:
    actor(CCustomMonster const& object);
    virtual ~actor();
    Fvector const& get_position() const;
    bool need_update() const;
    bool update_doors(doors_type const& doors, float average_speed);
    void on_door_destroy(door& door);
    pcstr get_name() const;
    CScriptGameObject* lua_game_object() const; //Alundaio
#ifdef DEBUG
    void render() const;
#endif // #ifdef DEBUG

private:
    using temp_doors_type = ScratchVector<door*>;

private:
    bool add_new_door(float average_speed, door* door, doors_type const& processed_doors, doors_type& locked_doors,
        temp_doors_type& new_doors, door_state state);
    void process_doors(float average_speed, doors_type& processed_doors, temp_doors_type const& new_doors,
        door_state start_state, door_state stop_state);
    void revert_states(doors_type& doors, door_state const state);
    // Whether the way of the creature leads its body into a leaf of the door that stands open, shut or between the two.
    bool goes_into(door const& door, float phase, float max_distance, float body) const;

private:
    doors_type m_open_doors;
    doors_type m_closed_doors;
#ifdef DEBUG
    doors_type m_detected_doors;
#endif // #ifdef DEBUG
    CCustomMonster const& m_object;

public:
    // Raised first thing in the destructor. A door looks at it before raising the use callback:
    // the creature's game object is already half torn down and must not reach Lua.
    bool destroying() const { return m_destroying; }

private:
    bool m_destroying{ false };
}; // class actor

} // namespace doors

#endif // #ifndef DOORS_ACTOR_H_INCLUDED
