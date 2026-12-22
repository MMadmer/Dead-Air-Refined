#pragma once
#include "ai/monsters/basemonster/base_monster.h"
#include "ai/monsters/controlled_entity.h"

class CTushkano : public CBaseMonster, public CControlledEntity<CTushkano>
{
    using inherited = CBaseMonster;
    using CControlled = CControlledEntity<CTushkano>;

public:
    CTushkano();
    ~CTushkano() override;

    void Load(LPCSTR section) override;
    void CheckSpecParams(u32 spec_params) override;
    pcstr get_monster_class_name() override { return "tushkano"; }

private:
    DECLARE_SCRIPT_REGISTER_FUNCTION(CGameObject);
};
