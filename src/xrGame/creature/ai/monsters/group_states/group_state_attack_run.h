#pragma once

#include "creature/ai/monsters/dog/dog_state.h"
#include "creature/ai/monsters/ai_monster_defs.h"

class CStateGroupAttackRun : public CDogState
{
    using inherited = CDogState;


    TTime m_next_encircle_tick{};
    TTime m_encircle_time{};
    Fvector m_encircle_dir{};

    TTime m_intercept_tick{};
    TTime m_intercept_length{};
    Fvector m_intercept{};

    TTime m_memorized_tick{};
    Fvector m_memorized_pos{};
    Fvector m_predicted_vel{};

public:
    using inherited::inherited;

    void initialize() override;
    void execute() override;
    void finalize() override;
    void critical_finalize() override;

    bool check_completion() override;
    bool check_start_conditions() override;
};
