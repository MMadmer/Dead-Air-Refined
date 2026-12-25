#pragma once

#include "creature/ai/monsters/state.h"

struct StateNode;

class CStateMonsterRestIdle : public CState
{
    using inherited = CState;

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
