#pragma once
#include "burer_state.h"

class CStateBurerAttack : public CBurerState
{
    using inherited = CBurerState;

public:
    using inherited::inherited;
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
};
