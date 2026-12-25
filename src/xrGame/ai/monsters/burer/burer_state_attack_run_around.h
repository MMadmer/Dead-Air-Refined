#pragma once
#include "burer_state.h"
#include "xrEngine/Feel_Touch.h"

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
