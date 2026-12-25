////////////////////////////////////////////////////////////////////////////
//	Module 		: stalker_alife_planner.h
//	Created 	: 25.03.2004
//  Modified 	: 27.09.2004
//	Author		: Dmitriy Iassenev
//	Description : Stalker ALife planner
////////////////////////////////////////////////////////////////////////////

#pragma once

#include "creature/action_planner_action_script.h"

class CPropertyStorage;

class CAI_Stalker;

class CStalkerALifePlanner : public CActionPlannerActionScript<CAI_Stalker>
{
private:
    using inherited = CActionPlannerActionScript<CAI_Stalker>;

public:
    CStalkerALifePlanner(CAI_Stalker* object = nullptr, LPCSTR action_name = "");
    ~CStalkerALifePlanner() override;
    void setup(CAI_Stalker* object, CPropertyStorage* storage) override;
    void add_evaluators();
    void add_actions();
};
