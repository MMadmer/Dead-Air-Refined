////////////////////////////////////////////////////////////////////////////
//	Module 		: stalker_base_action.h
//	Created 	: 25.03.2004
//  Modified 	: 27.09.2004
//	Author		: Dmitriy Iassenev
//	Description : Stalker base action
////////////////////////////////////////////////////////////////////////////

#pragma once

#include "creature/action_script_base.h"
#include "creature/ai/stalker/ai_stalker.h"

//////////////////////////////////////////////////////////////////////////
// CStalkerActionBase
//////////////////////////////////////////////////////////////////////////

class CStalkerActionBase : public CActionScriptBase<CAI_Stalker>
{
protected:
    using inherited = CActionScriptBase<CAI_Stalker>;
    using _condition_type = GraphEngineSpace::_solver_condition_type;
    using _value_type = GraphEngineSpace::_solver_value_type;

public:
    CStalkerActionBase(CAI_Stalker* object, LPCSTR action_name = "");
    virtual void initialize();
    virtual void execute();
    virtual void finalize();
    IC CAI_Stalker& object() const
    {
        VERIFY(m_object);
        return (*m_object);
    }
};

class CStalkerActionAlreadyDead final : public CStalkerActionBase
{
    using inherited = CStalkerActionBase;

public:
    CStalkerActionAlreadyDead(CAI_Stalker* object, LPCSTR action_name = "");
    void execute() override;
};
