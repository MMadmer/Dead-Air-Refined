#pragma once

#include "ai/monsters/basemonster/base_monster.h"
#include "ai/monsters/controlled_entity.h"

class CAI_Boar : public CBaseMonster, public CControlledEntity<CAI_Boar>
{
    using inherited = CBaseMonster;
    using CControlled = CControlledEntity<CAI_Boar>;

public:
    CAI_Boar();
    ~CAI_Boar() override;

    void Load(LPCSTR section) override;
    bool net_Spawn(CSE_Abstract* DC) override;
    void reinit() override;

    void UpdateCL() override;

    virtual bool CanExecRotationJump() { return true; }
    void CheckSpecParams(u32 spec_params) override;

    // look at enemy
    static void BoneCallback(CBoneInstance* B);

    float _velocity;
    float _cur_delta, _target_delta;
    bool look_at_enemy;

    bool ability_can_drag() override { return true; }
    pcstr get_monster_class_name() override { return "boar"; }

private:
    DECLARE_SCRIPT_REGISTER_FUNCTION(CGameObject);
};
