#pragma once

#include "creature/ai/monsters/dog/dog_state.h"

struct StateNode;

class CStateGroupRestIdle : public CDogState
{
    using inherited = CDogState;

    u32 m_target_node{};

public:
    using inherited::inherited;
    static std::span<const StateNode> tree();
    void initialize() override;
    void finalize() override;
    void critical_finalize() override;
    void reselect_state() override;
    void setup_substates() override;
};
