#pragma once
#include "creature/ai/monsters/state.h"
#include "xrEngine/ObjectRef.h"

class CEntityAlive;

class CStateMonsterEating : public CState
{
protected:
    using inherited = CState;

    static constexpr u32 TIME_TO_EAT = 20000;

protected:
    ObjectRef<CEntityAlive> corpse;
    u32 time_last_eat{};

public:
    using inherited::inherited;

    void initialize() override;
    void execute() override;

    bool check_start_conditions() override;
    bool check_completion() override;
};
