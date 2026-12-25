////////////////////////////////////////////////////////////////////////////
//	Module 		: stalker_danger_in_direction_planner.h
//	Created 	: 31.05.2005
//  Modified 	: 31.05.2005
//	Author		: Dmitriy Iassenev
//	Description : Stalker danger in direction planner class
////////////////////////////////////////////////////////////////////////////

#pragma once

#include "creature/action_planner_action_script.h"

class CPropertyStorage;

class CAI_Stalker;

class CStalkerDangerInDirectionPlanner : public CActionPlannerActionScript<CAI_Stalker>
{
private:
    using inherited = CActionPlannerActionScript<CAI_Stalker>;

protected:
    void add_evaluators();
    void add_actions();

public:
    CStalkerDangerInDirectionPlanner(CAI_Stalker* object = nullptr, LPCSTR action_name = "");
    void setup(CAI_Stalker* object, CPropertyStorage* storage) override;
    void initialize() override;
    void update() override;
    void finalize() override;
};
