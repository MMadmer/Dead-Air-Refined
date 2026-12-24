#include "StdAfx.h"
#include "pseudodog.h"
#include "ai/monsters/brains.h"
#include "Include/xrRender/KinematicsAnimated.h"
#include "sound_player.h"
#include "Level.h"
#include "ai_monster_space.h"
#include "ai/monsters/monster_velocity_space.h"
#include "ai/monsters/control_animation_base.h"
#include "ai/monsters/control_movement_base.h"

#ifdef _DEBUG
#include "xrAICore/Navigation/ai_object_location.h"
#include "level_debug.h"
#include "xrAICore/Navigation/level_graph.h"
#include "ai_space.h"
#include "alife_simulator.h"
#include "xrServerEntities/xrServer_Object_Base.h"
#include "xrServer.h"
#endif

CAI_PseudoDog::CAI_PseudoDog()
{
    com_man().add_ability(ControlCom::eControlJump);
    com_man().add_ability(ControlCom::eControlRotationJump);
}

IFactoryObject* CAI_PseudoDog::_construct()
{
    inherited::_construct();
    Brain = make_brain();
    return (this);
}

CAI_PseudoDog::~CAI_PseudoDog() = default;
void CAI_PseudoDog::reinit()
{
    inherited::reinit();

    m_time_became_angry = 0;
    time_growling = 0;

    com_man().add_rotation_jump_data("1", "2", "3", "4", deg(90));
}

void CAI_PseudoDog::Load(LPCSTR section)
{
    inherited::Load(section);

    m_anger_hunger_threshold = pSettings->r_float(section, "anger_hunger_threshold");
    m_anger_loud_threshold = pSettings->r_float(section, "anger_loud_threshold");

    PostLoad(section);
}

void CAI_PseudoDog::reload(LPCSTR section)
{
    inherited::reload(section);

    // load additional sounds
    sound().add(pSettings->r_string(section, "sound_psy_attack"), DEFAULT_SAMPLE_COUNT, SOUND_TYPE_MONSTER_ATTACKING,
        MonsterSound::eHighPriority + 3, MonsterSound::eBaseChannel, ePsyAttack, "bip01_head");

    // load jump params
    com_man().load_jump_data(nullptr, "run_jamp_0", "run_jamp_1", "run_jamp_2", MonsterMovement::eVelocityParameterRunNormal,
        MonsterMovement::eVelocityParameterRunNormal, 0);
}

void CAI_PseudoDog::CheckSpecParams(u32 spec_params)
{
    if ((spec_params & ASP_PSI_ATTACK) == ASP_PSI_ATTACK)
    {
        com_man().seq_run(anim().get_motion_id(eAnimAttackPsi));
    }

    if ((spec_params & ASP_THREATEN) == ASP_THREATEN)
    {
        anim().SetCurAnim(eAnimThreaten);
    }
}

void CAI_PseudoDog::HitEntityInJump(const CEntity* pEntity)
{
    SAAParam& params = anim().AA_GetParams("run_jamp_1");
    HitEntity(pEntity, params.hit_power, params.impulse, params.impulse_dir);
}

#ifdef _DEBUG
void CAI_PseudoDog::debug_on_key(int key) {}
#endif

xr_unique_ptr<CMonsterBrain> CAI_PseudoDog::make_brain()
{
    return xr_unique_ptr<CMonsterBrain>(xr_new<CMonsterBrain>(this, Brains::pseudodog));
}
