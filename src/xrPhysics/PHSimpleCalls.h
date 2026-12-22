#pragma once

#include "PHCommander.h"
#include "PHReqComparer.h"

#include "xrScriptEngine/ScriptExporter.hpp"

class CPhysicsShell;

class XRPHYSICS_API CPHCallOnStepCondition : public CPHCondition
{
    u64 m_step;

public:
    CPHCallOnStepCondition();
    bool obsolete() const override;
    bool is_true() override;
    IC void set_step(u64 step) { m_step = step; }
    void set_steps_interval(u64 steps);
    void set_time_interval(u32 time);
    void set_time_interval(float time);
    void set_global_time(float time);
    void set_global_time(u32 time);
#ifdef DEBUG
    u64 step() const { return m_step; }
#endif
private:
    IC bool time_out() const;

private:
    DECLARE_SCRIPT_REGISTER_FUNCTION();
};

class XRPHYSICS_API CPHExpireOnStepCondition : public CPHCallOnStepCondition
{
public:
    bool is_true() override { return true; }

private:
    DECLARE_SCRIPT_REGISTER_FUNCTION(CPHCallOnStepCondition);
};

class XRPHYSICS_API CPHShellBasedAction : public CPHAction
{
protected:
    CPhysicsShell* m_shell;

public:
    CPHShellBasedAction(CPhysicsShell* shell);

    virtual bool compare(const CPhysicsShell* shl) const { return shl == m_shell; }
    bool obsolete() const override;
};

class XRPHYSICS_API CPHConstForceAction : public CPHShellBasedAction
{
    Fvector m_force;

public:
    CPHConstForceAction(CPhysicsShell* shell, const Fvector& force);
    void run() override;

    bool compare(const CPHReqComparerV* v) const override { return v->compare(this); }
    bool compare(const CPhysicsShell* shl) const override { return CPHShellBasedAction::compare(shl); }
#ifdef DEBUG
    const Fvector& force() const { return m_force; }
#endif

private:
    DECLARE_SCRIPT_REGISTER_FUNCTION();
};

class CPHReqComparerHasShell : public CPHReqComparerV
{
    CPhysicsShell* m_shell;

public:
    CPHReqComparerHasShell(CPhysicsShell* shl);
    bool compare(const CPHConstForceAction* v) const override { return v->compare(m_shell); }
};
