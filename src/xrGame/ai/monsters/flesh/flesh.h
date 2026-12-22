#pragma once
#include "ai/monsters/basemonster/base_monster.h"
#include "ai/monsters/controlled_entity.h"

class CAI_Flesh : public CBaseMonster, public CControlledEntity<CAI_Flesh>
{
    using inherited = CBaseMonster;
    using CControlled = CControlledEntity<CAI_Flesh>;

public:
    CAI_Flesh();
    ~CAI_Flesh() override;

    void Load(LPCSTR section) override;
    bool net_Spawn(CSE_Abstract* DC) override;

    void CheckSpecParams(u32 spec_params) override;

    bool ability_can_drag() override { return true; }
    pcstr get_monster_class_name() override { return "flesh"; }

private:
    bool ConeSphereIntersection(
        Fvector ConeVertex, float ConeAngle, Fvector ConeDir, Fvector SphereCenter, float SphereRadius);

private:
    DECLARE_SCRIPT_REGISTER_FUNCTION(CGameObject);
};
