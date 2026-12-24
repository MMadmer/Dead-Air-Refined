#include "StdAfx.h"
#include "PHJointDestroyInfo.h"
#include "PhysicsCommon.h"
#include "console_vars.h"

CPHJointDestroyInfo::CPHJointDestroyInfo(float break_force) : m_sq_break_force(break_force * break_force), m_breaked(false) {}

bool CPHJointDestroyInfo::Update(const dJointFeedback& load)
{
    // One limit holds the forces and the torques alike: the strengths of the game's models are set by this rule.
    const dReal sq_limit = m_sq_break_force / ph_console::phBreakCommonFactor;
    if (dDOT(load.f1, load.f1) > sq_limit || dDOT(load.f2, load.f2) > sq_limit || dDOT(load.t1, load.t1) > sq_limit ||
        dDOT(load.t2, load.t2) > sq_limit)
        m_breaked = true;
    return m_breaked;
}
