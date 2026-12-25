#pragma once

#include "creature/ai/monsters/dog/dog_state.h"

struct StateNode;

class CStateGroupHearDangerousSound : public CDogState
{
protected:
    using inherited = CDogState;

    static constexpr float LEADER_RADIUS = 20.f;
    static constexpr u32 FIND_POINT_ATTEMPTS = 5;

protected:
    u32 m_target_node{};

public:
    using inherited::inherited;
    static std::span<const StateNode> tree();
    void reselect_state() override;
    void setup_substates() override;
};
