#pragma once

#include "ai/monsters/state.h"
#include "xrEngine/Feel_Touch.h"

class CBaseMonster;
struct StateNode;

class CStatePoltergeistAttackHidden : public CState
{
protected:
    using inherited = CState;

public:
    explicit CStatePoltergeistAttackHidden(CBaseMonster* monster);
    static std::span<const StateNode> tree();
    void initialize() override;
    void execute() override;
    bool check_home_point();

private:
    void select_target_for_move();

    float m_fly_radius{}; // m, round the enemy
    float m_fly_side_time{}; // s, on one side
    u32 m_fly_side_select_tick{};
    float m_fly_radius_factor{};
    bool m_fly_left{};
    Fvector m_target{};
    u32 m_target_vertex{};
};
