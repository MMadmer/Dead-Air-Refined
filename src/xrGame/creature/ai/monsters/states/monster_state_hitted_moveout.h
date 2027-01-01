#pragma once
#include "creature/ai/monsters/state.h"

class CStateMonsterHittedMoveOut : public CState
{
    using inherited = CState;

private:
    struct
    {
        Fvector position{};
        u32 node{};
    } target;

public:
    using inherited::inherited;
    void initialize() override;
    void execute() override;
    bool check_completion() override;

private:
    void select_target();
};
