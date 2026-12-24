#pragma once
#include "burer_state.h"

class CStateBurerAttackGravi : public CBurerState
{
    using inherited = CBurerState;

public:
    using inherited::inherited;

    void initialize() override;
    void execute() override;
    void finalize() override;
    void critical_finalize() override;
    bool check_start_conditions() override;
    bool check_completion() override;

private:
    enum
    {
        ACTION_GRAVI_STARTED,
        ACTION_GRAVI_CONTINUE,
        ACTION_GRAVI_FIRE,
        ACTION_WAIT_ANIM_END,
        ACTION_COMPLETED,

    } m_action;

    u32 m_time_gravi_started{};
    TTime m_next_gravi_allowed_tick{};
    TTime m_anim_end_tick{};
};
