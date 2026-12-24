#pragma once
#include "burer_state.h"

class CStateBurerAntiAim : public CBurerState
{
    using inherited = CBurerState;

public:
    using inherited::inherited;

    void initialize() override;
    void execute() override;
    bool check_start_conditions() override;
    bool check_completion() override;

private:
    TTime m_last_shield_started{};
    TTime m_next_particle_allowed{};
    float m_shield_start_anim_length_sec{};
    bool m_started{};
    bool m_allow_anti_aim{};
};
