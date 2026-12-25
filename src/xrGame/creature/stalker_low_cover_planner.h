////////////////////////////////////////////////////////////////////////////
//	Module 		: stalker_low_cover_planner.h
//	Created 	: 04.09.2007
//  Modified 	: 04.09.2007
//	Author		: Dmitriy Iassenev
//	Description : Stalker low cover planner
////////////////////////////////////////////////////////////////////////////

#include "creature/action_planner_action_script.h"

class CPropertyStorage;

#ifndef STALKER_LOW_COVER_PLANNER_H_INCLUDED
#define STALKER_LOW_COVER_PLANNER_H_INCLUDED

#include "creature/action_planner_action_script.h"

class CAI_Stalker;

class stalker_low_cover_planner : public CActionPlannerActionScript<CAI_Stalker>
{
private:
    using inherited = CActionPlannerActionScript<CAI_Stalker>;

private:
    void add_evaluators();
    void add_actions();

public:
    stalker_low_cover_planner(CAI_Stalker* object = nullptr, LPCSTR action_name = "");
    void setup(CAI_Stalker* object, CPropertyStorage* storage) override;
    void update() override;
    void initialize() override;
    void execute() override;
    void finalize() override;
};

#endif // STALKER_LOW_COVER_PLANNER_H_INCLUDED
