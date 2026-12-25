#pragma once
#include "creature/ai/monsters/burer/burer_state.h"

class CBaseMonster;

class CStateBurerAttackRunAround : public CBurerState
{
    using inherited = CBurerState;

    Fvector selected_point{};
    u32 time_started{};

    Fvector dest_direction{};
    u32 m_longest; // ms

public:
    explicit CStateBurerAttackRunAround(CBaseMonster* monster);
    void initialize() override;
    void execute() override;

    bool check_start_conditions() override;
    bool check_completion() override;
};
