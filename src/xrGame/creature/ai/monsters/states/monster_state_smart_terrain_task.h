#pragma once
#include "creature/ai/monsters/state.h"
#include "alife/alife_smart_terrain_task.h"

struct StateNode;

class CStateMonsterSmartTerrainTask : public CState
{
    using inherited = CState;

    CALifeSmartTerrainTask* m_current_task{};

public:
    using inherited::inherited;
    static std::span<const StateNode> tree();

    void initialize() override;
    void reselect_state() override;
    bool check_start_conditions() override;
    bool check_completion() override;
    void setup_substates() override;
    void check_force_state() override;
};
