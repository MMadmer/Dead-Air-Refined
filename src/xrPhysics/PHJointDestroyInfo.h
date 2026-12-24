#pragma once

#include <ode/common.h>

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
    // Whether a load of the last step has broken the joint.
    bool Update(const dJointFeedback& load);
};
