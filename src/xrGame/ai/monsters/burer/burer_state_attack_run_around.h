#pragma once
#include "burer_state.h"

class CStateBurerAttackRunAround : public CBurerState
{
    using inherited = CBurerState;

    Fvector selected_point{};
    u32 time_started{};

    Fvector dest_direction{};

public:
    using inherited::inherited;
    void initialize() override;
    void execute() override;

    bool check_start_conditions() override;
    bool check_completion() override;
};
