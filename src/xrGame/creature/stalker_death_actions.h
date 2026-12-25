////////////////////////////////////////////////////////////////////////////
//	Module 		: stalker_death_actions.h
//	Created 	: 25.03.2004
//  Modified 	: 26.03.2004
//	Author		: Dmitriy Iassenev
//	Description : Stalker death action classes
////////////////////////////////////////////////////////////////////////////

#pragma once

#include "creature/stalker_base_action.h"

class CAI_Stalker;

//////////////////////////////////////////////////////////////////////////
// CStalkerActionDead
//////////////////////////////////////////////////////////////////////////

class CStalkerActionDead : public CStalkerActionBase
{
protected:
    using inherited = CStalkerActionBase;

private:
    bool fire() const;

public:
    CStalkerActionDead(CAI_Stalker* object, LPCSTR action_name = "");
    void initialize() override;
    void execute() override;
};
