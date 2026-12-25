////////////////////////////////////////////////////////////////////////////
//	Created		: 24.06.2009
//	Author		: Dmitriy Iassenev
//	Copyright (C) GSC Game World - 2009
////////////////////////////////////////////////////////////////////////////

#include "doors.h"
#include "xrEngine/Feel_Touch.h"

#ifndef DOORS_DOOR_H_INCLUDED
#define DOORS_DOOR_H_INCLUDED

#include "Common/Noncopyable.hpp"
#include "doors.h"

class CPhysicObject;
struct Mover;

namespace doors
{
class actor;

// Who holds a mover open or shut. Where its leaves are is the mover's to say, what opens it is its script's.
class door : private Noncopyable
{
public:
    door(CPhysicObject& object);
    ~door();
    void change_state(actor* initiator, door_state state);
    void on_change_state(door_state const state);
#ifdef DEBUG
    LPCSTR get_name() const;
    shared_str get_initiators_ids() const;
    bool check_initiator(actor const* initiator) const;
#endif // #ifdef DEBUG

    void lock();
    void unlock();

    Fvector const& position() const;
    // Nothing for an object without a leaf, or whose leaf has come off.
    Mover const* mover() const;
    static float phase(door_state state);
    // Learns its leaves: the object has its physics now.
    void measure();
    // How far from its position, in the plan view, a leaf gets.
    float reach() const { return m_reach; }
    // How many seconds before it is reached it has to be asked for.
    float open_time() const;
    // The distance at which who goes at this speed begins to think of it.
    float notice_distance(float speed) const { return speed * open_time() + reach(); }
    bool is_common() const { return reach() <= g_door_common_length && open_time() <= g_door_common_open_time; }
    bool is_locked(door_state state) const;
    bool is_blocked(door_state state) const;

private:
    void change_state(actor* initiator, door_state start_state, door_state stop_state);
    void change_state(actor* initiator); //Alundaio: Pass the initiator

private:
    using actors_type = xr_vector<actor*>;

private:
    actors_type m_initiators;
    CPhysicObject& m_object;
    float m_reach;
    door_state m_state;
    door_state m_previous_state;
    door_state m_target_state;
    Fvector m_registered_position;
    bool m_locked;
}; // class door

} // namespace doors

#endif // #ifndef DOORS_DOOR_H_INCLUDED
