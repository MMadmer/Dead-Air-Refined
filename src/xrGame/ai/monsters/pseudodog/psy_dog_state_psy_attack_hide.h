#pragma once

#include "ai/monsters/state.h"
#include "xrEngine/Feel_Touch.h"

class CStatePsyDogHide : public CState
{
    using inherited = CState;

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
    bool check_start_conditions() override;

private:
    void select_target_point();
};
