////////////////////////////////////////////////////////////////////////////
//	Module 		: stalker_kill_wounded_planner.h
//	Created 	: 25.05.2006
//  Modified 	: 25.05.2006
//	Author		: Dmitriy Iassenev
//	Description : Stalker kill wounded planner
////////////////////////////////////////////////////////////////////////////

#pragma once

#include "creature/action_planner_action_script.h"

class CPropertyStorage;

class CAI_Stalker;

class CStalkerKillWoundedPlanner : public CActionPlannerActionScript<CAI_Stalker>
{
private:
    using inherited = CActionPlannerActionScript<CAI_Stalker>;

private:
    void add_evaluators();
    void add_actions();

public:
    CStalkerKillWoundedPlanner(CAI_Stalker* object = nullptr, LPCSTR action_name = "");
    ~CStalkerKillWoundedPlanner() override;
    void setup(CAI_Stalker* object, CPropertyStorage* storage) override;
    void update() override;
    void initialize() override;
    void execute() override;
    void finalize() override;
};
