////////////////////////////////////////////////////////////////////////////
//	Module 		: script_action_planner_action_wrapper.h
//	Created 	: 29.03.2004
//  Modified 	: 29.03.2004
//	Author		: Dmitriy Iassenev
//	Description : Script action planner action wrapper
////////////////////////////////////////////////////////////////////////////

#pragma once

#include "creature/action_planner_action.h"

class CPropertyStorage;

class CScriptGameObject;

class CScriptActionPlannerActionWrapper : public CScriptActionPlannerAction, public luabind::wrap_base
{
    using inherited = CScriptActionPlannerAction;

public:
    IC CScriptActionPlannerActionWrapper(CScriptGameObject* object = nullptr, LPCSTR action_name = "");
    void setup(CScriptGameObject* object, CPropertyStorage* storage) override;
    static void setup_static(CScriptActionPlannerAction* action, CScriptGameObject* object, CPropertyStorage* storage);
    void initialize() override;
    static void initialize_static(CScriptActionPlannerAction* action);
    void execute() override;
    static void execute_static(CScriptActionPlannerAction* action);
    void finalize() override;
    static void finalize_static(CScriptActionPlannerAction* action);
    _edge_value_type weight(const CSConditionState& condition0, const CSConditionState& condition1) const override;
    static _edge_value_type weight_static(
        CScriptActionPlannerAction* action, const CSConditionState& condition0, const CSConditionState& condition1);
};

#include "creature/script_action_planner_action_wrapper_inline.h"
