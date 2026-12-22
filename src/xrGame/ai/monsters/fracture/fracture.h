#pragma once
#include "ai/monsters/basemonster/base_monster.h"

class CStateManagerFracture;

class CFracture : public CBaseMonster
{
    using inherited = CBaseMonster;

public:
    CFracture();
    ~CFracture() override;

    void Load(LPCSTR section) override;
    void CheckSpecParams(u32 spec_params) override;

    pcstr get_monster_class_name() override { return "fracture"; }

private:
    DECLARE_SCRIPT_REGISTER_FUNCTION(CGameObject);
};
