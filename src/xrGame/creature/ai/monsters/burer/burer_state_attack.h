#pragma once
#include "creature/ai/monsters/burer/burer_state.h"
#include "creature/ai/monsters/ai_monster_defs.h"
#include "creature/ai/monsters/control_com_defs.h"

class CBaseMonster;
struct StateNode;

class CStateBurerAttack : public CBurerState
{
    using inherited = CBurerState;

public:
    explicit CStateBurerAttack(CBaseMonster* monster);
    static std::span<const StateNode> tree();

    void initialize() override;
    void execute() override;
    void finalize() override;
    void critical_finalize() override;
    bool check_control_start_conditions(ControlCom::EControlType type) override;

private:
    bool m_wait_state_end{};
    bool m_lost_delta_health{};
    bool m_allow_anti_aim{};
    float m_last_health{};
    TTime m_next_runaway_allowed_tick{};

    // Nearer than the first it runs away, farther than the second it comes up, m.
    float m_runaway_distance;
    float m_normal_distance;
};
