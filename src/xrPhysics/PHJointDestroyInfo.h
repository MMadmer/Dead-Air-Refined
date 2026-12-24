#pragma once

#include "Solver/SolverJoint.h"

// What a breakable joint bears and which parts it holds.
class CPHJointDestroyInfo
{
    friend class CPHShellSplitterHolder;
    friend class CPHShell;
    float m_sq_break_force;
    u16 m_end_element;
    u16 m_end_joint;
    bool m_breaked;

public:
    explicit CPHJointDestroyInfo(float break_force);
    IC bool Breaked() { return m_breaked; };
    // Whether the joint is broken, by what one of the bodies it holds has borne in the last step.
    bool Update(const Solver::Load& load);
};
