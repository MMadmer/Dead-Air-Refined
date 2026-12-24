#include "StdAfx.h"

#include "PHElement.h"
#include "PHShell.h"
#include "PHWorld.h"
#include "Solver/SolverWorld.h"

// A state tells of the element by the center of its own mass, whatever it carries.
Fvector CPHElement::shift_of_mass(const Fquaternion& turn) const
{
    Fmatrix place;
    place.rotation(turn);
    Fvector shift;
    place.transform_dir(shift, Fvector().sub(m_whole_mass.center, m_mass.center));
    return shift;
}

void CPHElement::get_State(SPHNetState& state)
{
    GetGlobalPositionDynamic(&state.position);
    getQuaternion(state.quaternion);
    state.position.sub(shift_of_mass(state.quaternion));
    state.previous_position.sub(m_poses[0].middle, shift_of_mass(m_poses[0].turn));
    state.previous_quaternion = m_poses[0].turn;
    get_LinearVel(state.linear_vel);
    get_AngularVel(state.angular_vel);
    getForce(state.force);
    getTorque(state.torque);
    state.enabled = isEnabled();
}

void CPHElement::set_State(const SPHNetState& state)
{
    const Fvector middle = Fvector().add(state.position, shift_of_mass(state.quaternion));
    const Fvector previous = Fvector().add(state.previous_position, shift_of_mass(state.previous_quaternion));
    SetGlobalPositionDynamic(middle);
    setQuaternion(state.quaternion);
    m_poses = {Pose{previous, state.previous_quaternion}, Pose{middle, state.quaternion}};
    m_flags.set(flUpdate, TRUE);
    set_LinearVel(state.linear_vel);
    set_AngularVel(state.angular_vel);
    setForce(state.force);
    setTorque(state.torque);
    if (!isActive())
        return;
    if (state.enabled)
    {
        m_shell->EnableObject();
        // Its rest is counted from the start again.
        if (simulated())
            ph_world->Bodies().wake(m_body);
    }
    else if (awake())
    {
        m_shell->DisableObject();
        Disable();
    }
}

void CPHElement::net_Export(NET_Packet& P)
{
    SPHNetState state;
    get_State(state);
    state.net_Export(P);
}
