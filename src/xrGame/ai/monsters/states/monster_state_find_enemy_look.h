#pragma once

#include "ai/monsters/state.h"
#include "xrEngine/Feel_Touch.h"

struct StateNode;

class CStateMonsterFindEnemyLook : public CState
{
    using inherited = CState;

    bool look_right_side{};
    u8 current_stage{};
    Fvector target_point{};

    Fvector current_dir{};
    Fvector start_position{};

    enum
    {
        eMoveToPoint = u32(0),
        eLookAround,
        eTurnToPoint
    };

public:
    using inherited::inherited;
    static std::span<const StateNode> tree();

    void initialize() override;
    void reselect_state() override;
    bool check_completion() override;
    void setup_substates() override;
};
