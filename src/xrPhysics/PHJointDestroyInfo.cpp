#include "StdAfx.h"
#include "PHJointDestroyInfo.h"
#include "console_vars.h"

CPHJointDestroyInfo::CPHJointDestroyInfo(float break_force) : m_sq_break_force(break_force * break_force), m_breaked(false) {}

bool CPHJointDestroyInfo::Update(const Solver::Load& load)
{
    // One limit holds the forces and the torques alike: the strengths of the game's models are set by this rule.
    const float sq_limit = m_sq_break_force / ph_console::phBreakCommonFactor;
    if (load.force.square_magnitude() > sq_limit || load.torque.square_magnitude() > sq_limit)
        m_breaked = true;
    return m_breaked;
}
