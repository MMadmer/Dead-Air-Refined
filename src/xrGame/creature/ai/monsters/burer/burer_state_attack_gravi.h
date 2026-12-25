#pragma once
#include "creature/ai/monsters/burer/burer_state.h"
#include "creature/ai/monsters/ai_monster_defs.h"

class CBaseMonster;

class GraviWave;

class CStateBurerAttackGravi : public CBurerState
{
    using inherited = CBurerState;

public:
    explicit CStateBurerAttackGravi(CBaseMonster* monster);

    void initialize() override;
    void execute() override;
    void finalize() override;
    void critical_finalize() override;
    bool check_start_conditions() override;
    bool check_completion() override;

private:
    // Nothing for a creature without one: it never comes to this state.
    GraviWave* const m_wave;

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
