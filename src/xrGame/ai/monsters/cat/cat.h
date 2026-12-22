#pragma once
#include "ai/monsters/basemonster/base_monster.h"

class CCat : public CBaseMonster
{
    using inherited = CBaseMonster;

public:
    CCat();
    ~CCat() override;

    void Load(LPCSTR section) override;
    void reinit() override;

    void UpdateCL() override;

    void CheckSpecParams(u32 spec_params) override;

    void try_to_jump();

    void HitEntityInJump(const CEntity* pEntity) override;

    pcstr get_monster_class_name() override { return "cat"; }

private:
    DECLARE_SCRIPT_REGISTER_FUNCTION(CGameObject);
};
