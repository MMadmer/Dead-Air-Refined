#pragma once
#include "burer_state.h"

class CStateBurerShield : public CBurerState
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
    TTime m_last_shield_started{};
    TTime m_next_particle_allowed{};
    float m_shield_start_anim_length_sec{};
    bool m_started{};
};
