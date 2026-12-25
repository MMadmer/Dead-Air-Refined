#pragma once
#include "ai/monsters/state.h"
#include "xrEngine/Feel_Touch.h"

class CStateMonsterHittedMoveOut : public CState
{
    using inherited = CState;

    static constexpr float DIST_TO_PATH_END = 1.5f;
    static constexpr float DIST_TO_HIT_POINT = 3.f;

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
