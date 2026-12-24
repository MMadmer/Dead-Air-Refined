#include "StdAfx.h"
#include "boar.h"
#include "ai/monsters/brains.h"
#include "Include/xrRender/KinematicsAnimated.h"
#include "ai/monsters/monster_velocity_space.h"
#include "game_object_space.h"
#include "ai/monsters/control_animation_base.h"
#include "ai/monsters/control_movement_base.h"

CAI_Boar::CAI_Boar()
{
    Brain.reset(xr_new<CMonsterBrain>(this, Brains::boar));

    CControlled::init_external(this);
}

CAI_Boar::~CAI_Boar() = default;
void CAI_Boar::Load(LPCSTR section)
{
    inherited::Load(section);

    if (!pSettings->line_exist(section, "is_friendly"))
        com_man().add_ability(ControlCom::eControlRunAttack);
    com_man().add_ability(ControlCom::eControlRotationJump);

    PostLoad(section);
}

void CAI_Boar::reinit()
{
    inherited::reinit();

    com_man().add_rotation_jump_data("stand_jump_left_0", nullptr, "stand_jump_right_0", nullptr, PI - PI_DIV_6,
        SControlRotationJumpData::eStopAtOnce | SControlRotationJumpData::eRotateOnce);
}

bool CAI_Boar::net_Spawn(CSE_Abstract* DC)
{
    if (!inherited::net_Spawn(DC))
        return (FALSE);

    if (!PPhysicsShell())
    {
        IKinematics* model = smart_cast<IKinematics*>(Visual());
        m_head_turn = model->AddLayer({.bone = model->LL_BoneID("bip01_head"), .kind = poses::LayerKind::BoneTurn});
    }

    _cur_delta = _target_delta = 0.f;
    _velocity = PI;
    look_at_enemy = false;
    return TRUE;
}

void CAI_Boar::CheckSpecParams(u32 spec_params)
{

}

void CAI_Boar::UpdateCL()
{
    inherited::UpdateCL();
    angle_lerp(_cur_delta, _target_delta, _velocity, client_update_fdelta());
    smart_cast<IKinematics*>(Visual())->SetLayer(
        m_head_turn, look_at_enemy ? Fmatrix().setHPB(0.f, -_cur_delta, 0.f) : Fidentity);
}
