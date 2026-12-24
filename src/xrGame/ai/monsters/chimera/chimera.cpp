#include "StdAfx.h"
#include "chimera.h"
#include "ai/monsters/brains.h"
#include "detail_path_manager.h"
#include "ai/monsters/monster_velocity_space.h"
#include "Level.h"
#include "sound_player.h"
#include "ai/monsters/control_animation_base.h"
#include "ai/monsters/control_movement_base.h"
#include "ai/monsters/control_path_builder_base.h"

CChimera::CChimera()
{
    Brain.reset(xr_new<CMonsterBrain>(this, Brains::chimera));
    com_man().add_ability(ControlCom::eControlJump);
}

CChimera::~CChimera() = default;
void CChimera::Load(LPCSTR section)
{
    inherited::Load(section);

    m_attack_params.attack_radius = READ_IF_EXISTS(pSettings, r_float, section, "attack_radius", 10.f);
    m_attack_params.prepare_jump_timeout = READ_IF_EXISTS(pSettings, r_u32, section, "prepare_jump_timeout", 2000);
    m_attack_params.attack_jump_timeout = READ_IF_EXISTS(pSettings, r_u32, section, "attack_jump_timeout", 1000);
    m_attack_params.stealth_timeout = READ_IF_EXISTS(pSettings, r_u32, section, "stealth_timeout", 2000);
    m_attack_params.force_attack_distance = READ_IF_EXISTS(pSettings, r_float, section, "force_attack_distance", 8);
    m_attack_params.num_attack_jumps = READ_IF_EXISTS(pSettings, r_u32, section, "num_attack_jumps", 4);
    m_attack_params.num_prepare_jumps = READ_IF_EXISTS(pSettings, r_u32, section, "num_prepare_jumps", 2);

    PostLoad(section);
}

EAction CChimera::CustomVelocityIndex2Action(u32 velocity_index)
{
    switch (velocity_index)
    {
    case MonsterMovement::eChimeraVelocityParameterJumpGround: return ACT_RUN;
    case MonsterMovement::eChimeraVelocityParameterPrepare: return ACT_RUN;
    }

    return ACT_STAND_IDLE;
}

void CChimera::reinit()
{
    inherited::reinit();

    move().load_velocity(cNameSect().c_str(), "Velocity_JumpGround", MonsterMovement::eChimeraVelocityParameterJumpGround);

    com_man().load_jump_data(nullptr, //"jump_attack_0",
        nullptr, //"jump_attack_0",
        "jump_attack_1", "jump_attack_2",
        u32(-1), // MonsterMovement::eVelocityParameterRunNormal,
        MonsterMovement::eChimeraVelocityParameterJumpGround, 0);
}

void CChimera::CheckSpecParams(u32 spec_params)
{
}

void CChimera::HitEntityInJump(const CEntity* pEntity)
{
    SAAParam& params = anim().AA_GetParams("jump_attack_1");

    HitEntity(pEntity, params.hit_power, params.impulse, params.impulse_dir);
}

void CChimera::jump(Fvector const& position, float const factor)
{
    com_man().script_jump(position, factor);
    sound().play(MonsterSound::eMonsterSoundAggressive);
}

void CChimera::UpdateCL() { inherited::UpdateCL(); }
