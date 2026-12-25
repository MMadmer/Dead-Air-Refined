#pragma once

#include "creature/ai/monsters/state.h"

struct StateNode;

class CStateMonsterAttackCamp : public CState
{
    using inherited = CState;

    static constexpr float MIN_DISTANCE_TO_ENEMY = 20.f;

private:
    u32 m_target_node{};

public:
    using inherited::inherited;
    static std::span<const StateNode> tree();

    void initialize() override;
    void finalize() override;
    void critical_finalize() override;
    bool check_completion() override;
    bool check_start_conditions() override;

    void reselect_state() override;
    void setup_substates() override;
};
