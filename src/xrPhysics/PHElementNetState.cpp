#include "StdAfx.h"

#include "PHElement.h"
#include "PHShell.h"
#include "PHWorld.h"
#include "Solver/SolverWorld.h"

extern CPHWorld* ph_world;

void CPHElement::get_State(SPHNetState& state)
{
    GetGlobalPositionDynamic(&state.position);
    getQuaternion(state.quaternion);
    state.previous_position = m_poses[0].middle;
    state.previous_quaternion = m_poses[0].turn;
    get_LinearVel(state.linear_vel);
    get_AngularVel(state.angular_vel);
    getForce(state.force);
    getTorque(state.torque);
    state.enabled = isEnabled();
}

void CPHElement::set_State(const SPHNetState& state)
{
    SetGlobalPositionDynamic(state.position);
    setQuaternion(state.quaternion);
    m_poses = {Pose{state.previous_position, state.previous_quaternion}, Pose{state.position, state.quaternion}};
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
