#pragma once
#include "ai/monsters/state.h"
#include "xrEngine/Feel_Touch.h"

struct StateNode;

class CStateMonsterDangerMoveToHomePoint : public CState
{
protected:
    using inherited = CState;

    u32 m_target_node{};
    bool m_skip_camp{};
    Fvector m_danger_pos{};

public:
    using inherited::inherited;
    static std::span<const StateNode> tree();
    void initialize() override;
    void finalize() override;
    void critical_finalize() override;

    bool check_start_conditions() override;
    bool check_completion() override;
    void reselect_state() override;
    void setup_substates() override;

private:
    Fvector& get_most_danger_pos();
};
