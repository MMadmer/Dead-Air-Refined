#pragma once

#include "creature/ai/monsters/state.h"
#include "xrEngine/ObjectRef.h"

class CEntityAlive;
struct StateNode;

class CStateMonsterEat : public CState
{
protected:
    using inherited = CState;

    static constexpr u32 TIME_NOT_HUNGRY = 20000;

protected:
    ObjectRef<const CEntityAlive> corpse;

    u32 m_time_last_eat{};

public:
    using inherited::inherited;
    static std::span<const StateNode> tree();

    void reinit() override;
    void initialize() override;
    void finalize() override;
    void critical_finalize() override;

    void reselect_state() override;
    void setup_substates() override;
    bool check_completion() override;
    bool check_start_conditions() override;

private:
    bool hungry();
};
