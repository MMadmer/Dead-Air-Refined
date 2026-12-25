////////////////////////////////////////////////////////////////////////////
//	Module 		: stalker_search_planner.h
//	Created 	: 03.10.2007
//  Modified 	: 03.10.2007
//	Author		: Dmitriy Iassenev
//	Description : Stalker search planner
////////////////////////////////////////////////////////////////////////////

#include "creature/action_planner_action_script.h"

class CPropertyStorage;

#ifndef STALKER_SEARCH_PLANNER_H_INCLUDED
#define STALKER_SEARCH_PLANNER_H_INCLUDED

#include "creature/action_planner_action_script.h"

class CAI_Stalker;

class CStalkerSearchPlanner : public CActionPlannerActionScript<CAI_Stalker>
{
private:
    using inherited = CActionPlannerActionScript<CAI_Stalker>;

private:
    void add_evaluators();
    void add_actions();

public:
    CStalkerSearchPlanner(CAI_Stalker* object = nullptr, LPCSTR action_name = "");
    void setup(CAI_Stalker* object, CPropertyStorage* storage) override;
    void update() override;
    void initialize() override;
    void finalize() override;
};

#endif // STALKER_SEARCH_PLANNER_H_INCLUDED
