#pragma once
#include "creature/ai/monsters/burer/burer_state.h"
#include "creature/ai/monsters/ai_monster_defs.h"

class CBaseMonster;

class Shield;

class CStateBurerShield : public CBurerState
{
    using inherited = CBurerState;

public:
    explicit CStateBurerShield(CBaseMonster* monster);

    void initialize() override;
    void execute() override;
    void finalize() override;
    void critical_finalize() override;
    bool check_start_conditions() override;
    bool check_completion() override;

private:
    // Nothing for a creature without one: it never comes to this state.
    Shield* const m_shield;

    TTime m_last_shield_started{};
    TTime m_next_particle_allowed{};
    float m_shield_start_anim_length_sec{};
    bool m_started{};
};
