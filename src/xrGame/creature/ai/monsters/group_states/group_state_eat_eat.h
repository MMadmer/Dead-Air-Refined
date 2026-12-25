#pragma once
#include "creature/ai/monsters/dog/dog_state.h"
#include "xrEngine/ObjectRef.h"

class CEntityAlive;

class CStateGroupEating : public CDogState
{
protected:
    using inherited = CDogState;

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
