#pragma once
#include "ai/monsters/state.h"

template <typename Object>
class CStateBurerShield : public CState<Object>
{
private:
    using inherited = CState<Object>;

public:
    CStateBurerShield(Object* obj);

    void initialize() override;
    void execute() override;
    void finalize() override;
    void critical_finalize() override;
    void remove_links(IGameObject* object) override { inherited::remove_links(object); }
    bool check_start_conditions() override;
    bool check_completion() override;

private:
    TTime m_last_shield_started;
    TTime m_next_particle_allowed;
    float m_shield_start_anim_length_sec;
    bool m_started;
};

#include "burer_state_attack_shield_inline.h"
