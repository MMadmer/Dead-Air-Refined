////////////////////////////////////////////////////////////////////////////
//	Module 		: stalker_combat_action_base.h
//	Created 	: 25.03.2004
//  Modified 	: 12.01.2007
//	Author		: Dmitriy Iassenev
//	Description : Stalker base combat action
////////////////////////////////////////////////////////////////////////////

#pragma once

#include "creature/stalker_base_action.h"

class CAI_Stalker;

class CCoverPoint;

class CStalkerActionCombatBase : public CStalkerActionBase
{
public:
    CStalkerActionCombatBase(CAI_Stalker* object, LPCSTR action_name = "");
    void initialize() override;
    void finalize() override;

protected:
    using inherited = CStalkerActionBase;

private:
    bool m_rises{}; // for the rest of the action
    bool m_steps{};
    u32 m_next_way{}; // the time another way out may be tried

    // Behind a parapet he rises, at a wall he steps to where his muzzle is free.
    void free_muzzle(const Fvector& target);

protected:
    void setup_cover(CCoverPoint const& cover);
    void select_queue_params(const float& distance, u32& min_queue_size, u32& max_queue_size, u32& min_queue_interval,
        u32& max_queue_interval) const;
    bool fire_make_sense() const;
    void fire();
    void aim_ready();
    void aim_ready_force_full();
    void play_panic_sound(
        u32 max_start_time = 0, u32 min_start_time = 0, u32 max_stop_time = 0, u32 min_stop_time = 0, u32 id = u32(-1));
    void play_attack_sound(
        u32 max_start_time = 0, u32 min_start_time = 0, u32 max_stop_time = 0, u32 min_stop_time = 0, u32 id = u32(-1));
    void play_start_search_sound(
        u32 max_start_time = 0, u32 min_start_time = 0, u32 max_stop_time = 0, u32 min_stop_time = 0, u32 id = u32(-1));
    void play_enemy_lost_sound(
        u32 max_start_time = 0, u32 min_start_time = 0, u32 max_stop_time = 0, u32 min_stop_time = 0, u32 id = u32(-1));
};
