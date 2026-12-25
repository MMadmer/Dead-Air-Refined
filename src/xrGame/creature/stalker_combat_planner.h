////////////////////////////////////////////////////////////////////////////
//	Module 		: stalker_combat_planner.h
//	Created 	: 25.03.2004
//  Modified 	: 27.09.2004
//	Author		: Dmitriy Iassenev
//	Description : Stalker combat planner
////////////////////////////////////////////////////////////////////////////

#pragma once

#include "creature/action_planner_action_script.h"

class CCoverPoint;
class CPropertyStorage;

class CAI_Stalker;

class CStalkerCombatPlanner : public CActionPlannerActionScript<CAI_Stalker>
{
public:
    enum
    {
        POST_COMBAT_WAIT_INTERVAL = 3000,
    };

private:
    using inherited = CActionPlannerActionScript<CAI_Stalker>;

private:
    u32 m_last_level_time;
    u16 m_last_enemy_id;
    bool m_last_wounded;

protected:
    void add_evaluators();
    void add_actions();

public:
    void on_best_cover_changed(const CCoverPoint* new_cover, const CCoverPoint* old_cover);

public:
    CStalkerCombatPlanner(CAI_Stalker* object = nullptr, LPCSTR action_name = "");
    ~CStalkerCombatPlanner() override;
    void setup(CAI_Stalker* object, CPropertyStorage* storage) override;
    void update() override;
    void initialize() override;
    void execute() override;
    void finalize() override;
    void save(NET_Packet& packet) override;
    void load(IReader& packet) override;
};
