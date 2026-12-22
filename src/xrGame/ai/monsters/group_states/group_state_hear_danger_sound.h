#pragma once

#include "ai/monsters/state.h"

template <typename _Object>
class CStateGroupHearDangerousSound : public CState<_Object>
{
    static constexpr float LEADER_RADIUS = 20.f;
    static constexpr u32 FIND_POINT_ATTEMPTS = 5;

protected:
    using inherited = CState<_Object>;
    using state_ptr = CState<_Object>*;

    u32 m_target_node;

public:
    CStateGroupHearDangerousSound(_Object* obj);
    ~CStateGroupHearDangerousSound() override {}
    void initialize() override;
    void reselect_state() override;
    void setup_substates() override;
    void remove_links(IGameObject* object) override { inherited::remove_links(object); }
};

#include "group_state_hear_danger_sound_inline.h"
