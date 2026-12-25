////////////////////////////////////////////////////////////////////////////
//	Module 		: script_action_wrapper.h
//	Created 	: 19.03.2004
//  Modified 	: 26.03.2004
//	Author		: Dmitriy Iassenev
//	Description : Script action wrapper
////////////////////////////////////////////////////////////////////////////

#pragma once

#include "creature/action_base.h"

class CPropertyStorage;
class CScriptGameObject;

class CScriptActionWrapper : public CScriptActionBase, public luabind::wrap_base
{
public:
    IC CScriptActionWrapper(CScriptGameObject* object = nullptr, LPCSTR action_name = "");
    void setup(CScriptGameObject* object, CPropertyStorage* storage) override;
    static void setup_static(CScriptActionBase* action, CScriptGameObject* object, CPropertyStorage* storage);
    void initialize() override;
    static void initialize_static(CScriptActionBase* action);
    void execute() override;
    static void execute_static(CScriptActionBase* action);
    void finalize() override;
    static void finalize_static(CScriptActionBase* action);
    edge_value_type weight(const CSConditionState& condition0, const CSConditionState& condition1) const override;
    static  edge_value_type weight_static(CScriptActionBase* action, const CSConditionState& condition0, const CSConditionState& condition1);
};

#include "script/script_action_wrapper_inline.h"
