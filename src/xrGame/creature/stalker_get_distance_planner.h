////////////////////////////////////////////////////////////////////////////
//	Module 		: stalker_get_distance_planner.h
//	Created 	: 25.07.2007
//  Modified 	: 25.07.2007
//	Author		: Dmitriy Iassenev
//	Description : Stalker get distance planner
////////////////////////////////////////////////////////////////////////////

#pragma once

#include "creature/action_planner_action_script.h"

class CPropertyStorage;

class CAI_Stalker;

class CStalkerGetDistancePlanner : public CActionPlannerActionScript<CAI_Stalker>
{
private:
    using inherited = CActionPlannerActionScript<CAI_Stalker>;

private:
    void add_evaluators();
    void add_actions();

public:
    CStalkerGetDistancePlanner(CAI_Stalker* object = nullptr, LPCSTR action_name = "");
    ~CStalkerGetDistancePlanner() override;
    void setup(CAI_Stalker* object, CPropertyStorage* storage) override;
};
