////////////////////////////////////////////////////////////////////////////
//	Module 		: stalker_planner.h
//	Created 	: 26.03.2004
//  Modified 	: 26.03.2004
//	Author		: Dmitriy Iassenev
//	Description : Stalker planner class
////////////////////////////////////////////////////////////////////////////

#pragma once

#include "creature/action_planner_script.h"
#include "creature/action_script_base.h"
#include "creature/action_planner_action_script.h"
#include "creature/action_planner.h"

class CAI_Stalker;

class CStalkerPlanner : public CActionPlannerScript<CAI_Stalker>
{
protected:
    using inherited = CActionPlannerScript<CAI_Stalker>;
    using CAction = CActionScriptBase<CAI_Stalker>;
    using _value_type = GraphEngineSpace::_solver_value_type;
    using _condition_type = GraphEngineSpace::_solver_condition_type;
    using CActionPlannerAction = CActionPlannerActionScript<CAI_Stalker>;

private:
    bool m_affect_cover;
    bool m_active;

protected:
    void add_evaluators();
    void add_actions();
public:
    virtual LPCSTR action2string(const _action_id_type& action_id);
    virtual LPCSTR property2string(const _condition_type& property_id);

public:
    CStalkerPlanner();
    virtual ~CStalkerPlanner();
    virtual void setup(CAI_Stalker* object);
    virtual void update(u32 time_delta);
    IC void affect_cover(bool value);
    IC bool affect_cover() const;
    IC void active(bool value);
    IC bool active() const;

    virtual LPCSTR object_name() const;
};

#include "creature/stalker_planner_inline.h"
