#pragma once
#include "creature/ai/monsters/dog/dog_state.h"
#include "creature/ai/monsters/ai_monster_defs.h"

struct StateNode;

class CStateGroupAttackMoveToHomePoint : public CDogState
{
protected:
    using inherited = CDogState;

    u32 m_target_node{};
    bool m_skip_camp{};

    TTime m_first_tick_enemy_inaccessible{};
    TTime m_last_tick_enemy_inaccessible{};
    TTime m_state_started{};

public:
    using inherited::inherited;
    static std::span<const StateNode> tree();
    void initialize() override;
    void finalize() override;
    void critical_finalize() override;
    bool check_start_conditions() override;
    bool check_completion() override;

    void reselect_state() override;
    void setup_substates() override;

    bool enemy_inaccessible();
};
