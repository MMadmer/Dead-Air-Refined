#include "StdAfx.h"
#include "cat.h"
#include "ai/monsters/brains.h"
#include "Include/xrRender/KinematicsAnimated.h"
#include "ai/monsters/monster_velocity_space.h"
#include "ai/monsters/control_animation_base.h"
#include "ai/monsters/control_movement_base.h"

CCat::CCat() { Brain.reset(xr_new<CMonsterBrain>(this, Brains::cat)); }
CCat::~CCat() = default;
void CCat::Load(LPCSTR section)
{
    inherited::Load(section);

    PostLoad(section);
}

void CCat::reinit()
{
    inherited::reinit();

    MotionID def1, def2, def3;
    IKinematicsAnimated* pSkel = smart_cast<IKinematicsAnimated*>(Visual());

    def1 = pSkel->ID_Cycle_Safe("jump_attack_0");
    VERIFY(def1);
    def2 = pSkel->ID_Cycle_Safe("jump_attack_1");
    VERIFY(def2);
    def3 = pSkel->ID_Cycle_Safe("jump_attack_2");
    VERIFY(def3);

}

void CCat::try_to_jump()
{
    IGameObject* target = const_cast<CEntityAlive*>(EnemyMan.get_enemy());
    if (!target || !EnemyMan.see_enemy_now())
        return;
}

void CCat::CheckSpecParams(u32 spec_params)
{
    if ((spec_params & ASP_CHECK_CORPSE) == ASP_CHECK_CORPSE)
    {
        com_man().seq_run(anim().get_motion_id(eAnimCheckCorpse));
    }

    if ((spec_params & ASP_ROTATION_JUMP) == ASP_ROTATION_JUMP)
    {

        //// calculate angular speed

        // return;
    }
}

void CCat::UpdateCL() { inherited::UpdateCL(); }
void CCat::HitEntityInJump(const CEntity* pEntity)
{
    SAAParam& params = anim().AA_GetParams("jump_attack_2");
    HitEntity(pEntity, params.hit_power, params.impulse, params.impulse_dir);
}
