#pragma once
#include "ai/monsters/basemonster/base_monster.h"

class CSnork : public CBaseMonster
{
    using inherited = CBaseMonster;

    SVelocityParam m_fsVelocityJumpPrepare;
    SVelocityParam m_fsVelocityJumpGround;

public:
    CSnork();
    ~CSnork() override;

    void Load(LPCSTR section) override;
    void reinit() override;
    void UpdateCL() override;
    void CheckSpecParams(u32 spec_params) override;
    void jump(const Fvector& position, float factor) override;
    bool ability_jump_over_physics() override { return true; }
    bool ability_distant_feel() override { return true; }
    bool ability_can_drag() override { return true; }
    void HitEntityInJump(const CEntity* pEntity) override;

    bool find_geometry(Fvector& dir);
    float trace(const Fvector& dir);

    bool trace_geometry(const Fvector& d, float& range);

    bool check_start_conditions(ControlCom::EControlType type) override;
    void on_activate_control(ControlCom::EControlType) override;
    pcstr get_monster_class_name() override { return "snork"; }
    bool run_home_point_when_enemy_inaccessible() const override { return false; }

private:
#ifdef _DEBUG
    void debug_on_key(int key) override;
#endif

public:
    u32 m_target_node;
    bool start_threaten;

private:
    DECLARE_SCRIPT_REGISTER_FUNCTION(CGameObject);
};
