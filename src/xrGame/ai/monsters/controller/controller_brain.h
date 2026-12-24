#pragma once

#include "ai/monsters/monster_brain.h"

class CController;

class CControllerBrain : public CMonsterBrain
{
    using inherited = CMonsterBrain;

    CController* const object;

public:
    explicit CControllerBrain(CController* monster);

    void reinit() override;
    bool check_control_start_conditions(ControlCom::EControlType type) override;
};
