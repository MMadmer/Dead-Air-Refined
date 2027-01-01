////////////////////////////////////////////////////////////////////////////
//	Created		: 24.06.2009
//	Author		: Dmitriy Iassenev
//	Copyright (C) GSC Game World - 2009
////////////////////////////////////////////////////////////////////////////

#include "pch_script.h"
#include "creature/doors_door.h"
#include "object/PhysicObject.h"
#include "creature/movers.h"
#include "xrScriptEngine/script_callback_ex.h"
#include "object/script_game_object.h"
#include "creature/doors_actor.h"
#include "Common/world/Mover.h"
#include "object/GameObject.h"

using doors::door;
using doors::actor;
using doors::door_state;

[[maybe_unused]] static bool valid(door_state const state)
{
    return (state == doors::door_state_open) || (state == doors::door_state_closed);
}

static float reach_of(Mover const& mover, Fvector const& centre)
{
    float result = doors::g_habits->least_reach;
    for (size_t leaf = 0; leaf < mover.leaves.size(); ++leaf)
    {
        for (float const phase : {0.f, .5f, 1.f})
        {
            Fobb const box = mover.box(leaf, phase);
            for (int corner = 0; corner < 8; ++corner)
            {
                Fvector point = box.m_translate;
                point.mad(box.m_rotate.i, corner & 1 ? box.m_halfsize.x : -box.m_halfsize.x);
                point.mad(box.m_rotate.j, corner & 2 ? box.m_halfsize.y : -box.m_halfsize.y);
                point.mad(box.m_rotate.k, corner & 4 ? box.m_halfsize.z : -box.m_halfsize.z);
                result = std::max(result, point.distance_to_xz(centre));
            }
        }
    }
    return result;
}

door::door(CPhysicObject& object)
    : m_object(object), m_reach(g_habits->least_reach), m_state(door_state_open), m_previous_state(door_state_open),
      m_target_state(door_state_open), m_registered_position(object.Position()), m_locked(false)
{
    m_object.spatial.type |= STYPE_VISIBLEFORAI;
}

door::~door()
{
    m_object.spatial.type &= ~STYPE_VISIBLEFORAI;

    if (m_initiators.empty())
        return;

    actors_type::const_iterator i = m_initiators.begin();
    actors_type::const_iterator const e = m_initiators.end();
    for (; i != e; ++i)
        (*i)->on_door_destroy(*this);
}

void door::measure()
{
    if (Mover const* const leaves = mover())
        m_reach = reach_of(*leaves, m_registered_position);
    else
        Msg("! [%s] is registered as a door, but its model [%s] has no bone [door] on a hinge or a slide: nobody will open it",
            m_object.cName().c_str(), m_object.cNameVisual().c_str());
}

Fvector const& door::position() const
{
    VERIFY(valid(m_state));
    VERIFY(valid(m_target_state));
    VERIFY(valid(m_previous_state));

    return m_registered_position;
}

Mover const* door::mover() const
{
    movers::Moving const* const moving = m_object.mover();
    return moving && moving->valid() ? &moving->mover() : nullptr;
}

float door::phase(door_state const state) { return state == door_state_open ? 1.f : 0.f; }

float door::open_time() const
{
    movers::Moving const* const moving = m_object.mover();
    return clampr(moving ? moving->travel() : 0.f, g_habits->least_open_time, g_habits->longest_open_time);
}

bool door::is_locked(door_state const state) const
{
    VERIFY(valid(state));
    VERIFY(valid(m_state));
    VERIFY(valid(m_target_state));
    VERIFY(valid(m_previous_state));

    if (m_state != state)
        return m_locked;

    return false;
}

bool door::is_blocked(door_state const state) const
{
    VERIFY(valid(m_state));
    VERIFY(valid(m_target_state));
    VERIFY(valid(m_previous_state));

    if (m_initiators.empty())
        return false;

    return (m_target_state != state);
}

void door::lock()
{
    VERIFY(valid(m_state));
    VERIFY(valid(m_target_state));
    VERIFY(valid(m_previous_state));

    VERIFY(!m_locked);
    m_locked = true;
}

void door::unlock()
{
    VERIFY(valid(m_state));
    VERIFY(valid(m_target_state));
    VERIFY(valid(m_previous_state));

    VERIFY(m_locked);
    m_locked = false;
}

//Alundaio: Modified to pass the initiator to ph_door:use_callback
void door::change_state(actor* initiator)
{
    VERIFY(valid(m_state));
    VERIFY(valid(m_target_state));
    VERIFY(valid(m_previous_state));

    if (m_state == m_target_state)
        return;

    if (!m_object.is_spawned())
        return;

    // The use callback must never hand Lua a nil user: reading who:id() is the first thing every
    // consumer of it does, so a nil initiator crashes whichever script happens to be registered.
    // A state change nobody explicitly asked for (the physics finished a movement, see
    // on_change_state) is still caused by whoever is holding the door open, which is the honest
    // answer here; with nobody holding it nothing used the door and there is no event to report.
    actor* const user = initiator ? initiator : (m_initiators.empty() ? nullptr : m_initiators.front());
    if (!user)
        return;

    // A stalker being destroyed reverts its doors from its destructor, and this used to hand Lua
    // the game object of that half-destroyed stalker (read at -1 inside the callback). The door
    // still changes state - it closes because its holder ceased to exist, not because anyone used
    // it - so only the script notification is skipped.
    if (user->destroying())
        return;

    if (const auto& listener = m_object.callback(GameObject::eUseObject))
        listener(m_object.lua_game_object(), static_cast<CScriptGameObject*>(user->lua_game_object()));
}
//Alundaio: END

void door::change_state(actor* const initiator, door_state const start_state, door_state const stop_state)
{
    VERIFY(valid(start_state));
    VERIFY(valid(stop_state));

    VERIFY(valid(m_state));
    VERIFY(valid(m_target_state));
    VERIFY(valid(m_previous_state));

    if (m_initiators.empty())
    {
        m_initiators.push_back(initiator);
        m_target_state = start_state;
        change_state(initiator); //Alundaio: Pass the initiator! We need to know who is trying to open door!
        return;
    }

    if (m_target_state == start_state)
    {
        VERIFY(std::find(m_initiators.begin(), m_initiators.end(), initiator) == m_initiators.end());
        m_initiators.push_back(initiator);
        return;
    }

    VERIFY(m_target_state == stop_state);
    actors_type::iterator const found = std::find(m_initiators.begin(), m_initiators.end(), initiator);
    if (found != m_initiators.end())
    {
        m_initiators.erase(found);
    }

    if (!m_initiators.empty())
        return;

    if (m_previous_state != stop_state)
    {
        m_target_state = m_previous_state;
        change_state(initiator); //Alundaio: Pass the initiator! We need to know who is trying to open door!
    }
    else
        VERIFY(m_previous_state == stop_state);
}

void door::change_state(actor* const initiator, doors::door_state const state)
{
    VERIFY(valid(state));
    VERIFY(valid(m_state));
    VERIFY(valid(m_target_state));
    VERIFY(valid(m_previous_state));

    change_state(initiator, state, state == door_state_open ? door_state_closed : door_state_open);
}

void door::on_change_state(door_state const state)
{
    VERIFY(valid(state));
    VERIFY(valid(m_state));
    VERIFY(valid(m_target_state));
    VERIFY(valid(m_previous_state));

    //	this could happen when doors hasn't been open but is used to be closed already or vice versa
    //	VERIFY						( m_state == door_state_open );
    m_state = state;

    if (m_initiators.empty())
    {
        m_previous_state = state;
        return;
    }

    change_state(nullptr); //Alundaio: NULL - the initiator still holding the door is used instead
}
