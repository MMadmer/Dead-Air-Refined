////////////////////////////////////////////////////////////////////////////
//	Module 		: ai_rat.cpp
//	Created 	: 23.04.2002
//  Modified 	: 07.11.2002
//	Author		: Dmitriy Iassenev
//	Description : AI Behaviour for monster "Rat"
////////////////////////////////////////////////////////////////////////////

#include "StdAfx.h"
#include "creature/ai/monsters/rats/ai_rat.h"
#include "xrPhysics/PhysicsShell.h"
#include "xrAICore/Navigation/game_graph.h"
#include "xrAICore/Navigation/game_level_cross_table.h"
#include "alife/xrServer_Objects_ALife_Monsters.h"
#include "base/ai/monsters/rats/ai_rat_space.h"
#include "Include/xrRender/KinematicsAnimated.h"
#include "creature/detail_path_manager.h"
#include "xrAICore/Navigation/ai_object_location.h"
#include "creature/enemy_manager.h"
#include "creature/memory_manager.h"
#include "creature/movement_manager.h"
#include "alife/location_manager.h"
#include "xrSound/SoundTypes.h"
#include "creature/sound_player.h"
#include "creature/ai/monsters/rats/ai_rat_impl.h"
#include "base/ai_space.h"
#include "creature/rat_state_manager.h"
#include "creature/rat_states.h"
#include "creature/before_hit.h"
#include "Common/object_broker.h"
#include "creature/ai/monsters/ai_monster_squad_manager.h"
#include "creature/ai/monsters/ai_monster_squad.h"
#include "xrAICore/Navigation/PatrolPath/patrol_path_storage.h"
#include "xrAICore/Navigation/PatrolPath/patrol_path.h"
#include "base/ai_monster_space.h"
#include "alife/ai_trace.h"
#include "creature/creature_pose.h"
#include "object/Entity.h"
#include "object/GameObject.h"
#include "object/group_hierarchy_holder.h"
#include "base/Hit.h"
#include "item/inventory_item.h"
#include "object/Level.h"
#include "object/PhysicsShellHolder.h"
#include "object/script_entity.h"
#include "object/seniority_hierarchy_holder.h"
#include "object/squad_hierarchy_holder.h"
#include "object/team_hierarchy_holder.h"
#include "alife/xrServer_Object_Base.h"
#include "creature/ai/monsters/rats/rat_rules.h"
#include "xrCore/Tuning.h"

namespace
{
struct RatBody
{
    Fvector3 centre, half_size;
    float first_aim;
    void Read(const Tuning::Section& in)
    {
        in(centre, "centre");
        in(half_size, "half_size");
        in(first_aim, "first_aim");
    }
};
const Tuning::Table<RatBody> g_rat_body{"engine_rat_body"};

struct RatVoice
{
    u32 variants, die, hurt, attack, eat, idle;
    void Read(const Tuning::Section& in)
    {
        in(variants, "variants");
        in(die, "die");
        in(hurt, "hurt");
        in(attack, "attack");
        in(eat, "eat");
        in(idle, "idle");
    }
};
const Tuning::Table<RatVoice> g_rat_voice{"engine_rat_voice"};

struct RatPitch
{
    float standing, slow, fast, attack;
    void Read(const Tuning::Section& in)
    {
        in(standing, "standing");
        in(slow, "slow");
        in(fast, "fast");
        in(attack, "attack");
    }
};
const Tuning::Table<RatPitch> g_rat_pitch{"engine_rat_pitch"};
} // namespace

using namespace RatSpace;

CAI_Rat::CAI_Rat()
{
    init();
}

CAI_Rat::~CAI_Rat() { delete_data(m_state_manager); }
void CAI_Rat::init()
{
    m_tAction = eRatActionNone;
    m_hit_direction.set(0, 0, 1);
    m_hit_time = 0;
    m_tpCurrentGlobalAnimation.invalidate();
    m_played = {};
    m_bite.drop();
    m_bFiring = false;
    m_previous_query_time = 0;
    const float first_aim = g_rat_body->first_aim;
    m_tGoalDir.set(first_aim * (Random.randF() - Random.randF()), first_aim * (Random.randF() - Random.randF()),
        first_aim * (Random.randF() - Random.randF()));
    m_tCurrentDir = m_tGoalDir;
    m_tHPB.set(0, 0, 0);
    m_fDHeading = 0;
    m_fGoalChangeTime = 0.f;
    m_tLastSound.tpEntity = nullptr;
    m_tLastSound.dwTime = 0;
    m_tLastSound.eSoundType = SOUND_TYPE_NO_SOUND;
    m_bNoWay = false;
    m_dwMoraleLastUpdateTime = 0;
    m_bStanding = false;
    m_bActive = false;
    m_dwStartAttackTime = 0;
    m_saved_impulse = 0.f;
    m_bMoving = false;
    m_bCanAdjustSpeed = false;
    m_bStraightForward = false;
    m_turning = false;
    time_old_attack = 0;
    m_squad_count = u32(-1);
    m_current_way_point = u32(-1);
}

void CAI_Rat::init_state_manager()
{
    m_state_manager = xr_new<rat_state_manager>();
    m_state_manager->construct(this);
    fire(false);

    m_state_manager->add_state(aiRatDeath, xr_new<rat_state_death>());
    m_state_manager->add_state(aiRatFreeActive, xr_new<rat_state_free_active>());
    m_state_manager->add_state(aiRatFreePassive, xr_new<rat_state_free_passive>());
    m_state_manager->add_state(aiRatAttackRange, xr_new<rat_state_attack_range>());
    m_state_manager->add_state(aiRatAttackMelee, xr_new<rat_state_attack_melee>());
    m_state_manager->add_state(aiRatUnderFire, xr_new<rat_state_under_fire>());
    m_state_manager->add_state(aiRatRetreat, xr_new<rat_state_retreat>());
    m_state_manager->add_state(aiRatPursuit, xr_new<rat_state_pursuit>());
    m_state_manager->add_state(aiRatFreeRecoil, xr_new<rat_state_free_recoil>());
    m_state_manager->add_state(aiRatReturnHome, xr_new<rat_state_return_home>());
    m_state_manager->add_state(aiRatEatCorpse, xr_new<rat_state_eat_corpse>());
    m_state_manager->add_state(aiRatNoWay, xr_new<rat_state_no_way>());

    m_state_manager->push_state(aiRatFreeActive);
}

void CAI_Rat::reinit()
{
    inherited::reinit();
    CEatableItem::reinit();
    init();
    init_state_manager();
}

void CAI_Rat::reload(LPCSTR section)
{
    inherited::reload(section);
    CEatableItem::reload(section);
    LPCSTR head_bone_name = pSettings->r_string(section, "bone_head");
    const RatVoice& voice = *g_rat_voice;
    sound().add(pSettings->r_string(section, "sound_death"), voice.variants, SOUND_TYPE_MONSTER_DYING, voice.die,
        u32(eRatSoundMaskDie), eRatSoundDie, head_bone_name);
    sound().add(pSettings->r_string(section, "sound_hit"), voice.variants, SOUND_TYPE_MONSTER_INJURING, voice.hurt,
        u32(eRatSoundMaskInjuring), eRatSoundInjuring, head_bone_name);
    sound().add(pSettings->r_string(section, "sound_attack"), voice.variants, SOUND_TYPE_MONSTER_ATTACKING,
        voice.attack, u32(eRatSoundMaskAttack), eRatSoundAttack, head_bone_name);
    sound().add(pSettings->r_string(section, "sound_voice"), voice.variants, SOUND_TYPE_MONSTER_TALKING, voice.idle,
        u32(eRatSoundMaskVoice), eRatSoundVoice, head_bone_name);
    sound().add(pSettings->r_string(section, "sound_eat"), voice.variants, SOUND_TYPE_MONSTER_EATING, voice.eat,
        u32(eRatSoundMaskEat), eRatSoundEat, head_bone_name);
}

void CAI_Rat::Die(IGameObject* who)
{
    inherited::Die(who);

    m_eCurrentState = aiRatDeath;

    m_flags.set(FCanTake, TRUE);

    SelectAnimation(XFORM().k, movement().detail().direction(), movement().speed());

    sound().play(eRatSoundDie);

    update_morale_broadcast(m_fMoraleDeathQuant, m_fMoraleDeathDistance);

    CGroupHierarchyHolder& Group = Level().seniority_holder().team(g_Team()).squad(g_Squad()).group(g_Group());
    vfRemoveActiveMember();
    vfRemoveStandingMember();
    --(Group.m_dwAliveCount);
    m_eCurrentState = aiRatDeath;
}

void CAI_Rat::Load(LPCSTR section)
{
    init();

    inherited::Load(section);
    CEatableItem::Load(section);

    // initialize start position
    Fvector P = Position();
    P.x += ::Random.randF();
    P.z += ::Random.randF();

    // active\passive
    m_fChangeActiveStateProbability = pSettings->r_float(section, "ChangeActiveStateProbability");
    m_dwPassiveScheduleMin = pSettings->r_s32(section, "PassiveScheduleMin");
    m_dwPassiveScheduleMax = pSettings->r_s32(section, "PassiveScheduleMax");
    m_dwActiveCountPercent = pSettings->r_s32(section, "ActiveCountPercent");
    m_dwStandingCountPercent = pSettings->r_s32(section, "StandingCountPercent");

    // eye shift
    m_tEyeShift.y = pSettings->r_float(section, "EyeYShift");

    // former constants
    m_dwLostMemoryTime = pSettings->r_s32(section, "LostMemoryTime");
    m_dwLostRecoilTime = pSettings->r_s32(section, "LostRecoilTime");
    m_fUnderFireDistance = pSettings->r_float(section, "UnderFireDistance");
    m_dwRetreatTime = pSettings->r_s32(section, "RetreatTime");
    m_fRetreatDistance = pSettings->r_float(section, "RetreatDistance");
    m_fAttackStraightDistance = pSettings->r_float(section, "AttackStraightDistance");
    m_fStableDistance = pSettings->r_float(section, "StableDistance");
    m_fWallMinTurnValue = pSettings->r_float(section, "WallMinTurnValue") / 180.f * PI;
    m_fWallMaxTurnValue = pSettings->r_float(section, "WallMaxTurnValue") / 180.f * PI;

    m_fAngleSpeed = pSettings->r_float(section, "AngleSpeed");
    m_fSafeGoalChangeDelta = pSettings->r_float(section, "GoalChangeDelta");
    m_tGoalVariation = pSettings->r_fvector3(section, "GoalVariation");

    m_fMoraleDeathDistance = pSettings->r_float(section, "MoraleDeathDistance");
    m_dwActionRefreshRate = pSettings->r_s32(section, "ActionRefreshRate");

    SetMaxHealth(pSettings->r_float(section, "MaxHealthValue"));
    m_fSoundThreshold = pSettings->r_float(section, "SoundThreshold");

    m_bEatMemberCorpses = pSettings->r_bool(section, "EatMemberCorpses");
    m_bCannibalism = pSettings->r_bool(section, "Cannibalism");
    m_dwEatCorpseInterval = pSettings->r_s32(section, "EatCorpseInterval");

    m_fNullASpeed = pSettings->r_float(section, "AngularStandSpeed") / 180.f * PI; // PI_MUL_2
    m_fMinASpeed = pSettings->r_float(section, "AngularMinSpeed") / 180.f * PI; // PI_MUL_2
    m_fMaxASpeed = pSettings->r_float(section, "AngularMaxSpeed") / 180.f * PI; //.2f
    m_fAttackASpeed = pSettings->r_float(section, "AngularAttackSpeed") / 180.f * PI; //.15f;

    m_phMass = pSettings->r_float(section, "corp_mass");
    m_dwActiveScheduleMin = shedule.t_min;
    m_dwActiveScheduleMax = shedule.t_max;
}

bool CAI_Rat::net_Spawn(CSE_Abstract* DC)
{
    //////////////////////////////////////////////////////////////////////////
    CSE_Abstract* e = (CSE_Abstract*)(DC);
    CSE_ALifeMonsterRat* tpSE_Rat = smart_cast<CSE_ALifeMonsterRat*>(e);

    // model
    if (!inherited::net_Spawn(DC))
        return (FALSE);
    // model
    if (!CEatableItem::net_Spawn(DC))
        return (FALSE);

    monster_squad().register_member(this);

    // personal characteristics
    movement().m_body.current.yaw = movement().m_body.target.yaw = -tpSE_Rat->o_torso.yaw;
    movement().m_body.current.pitch = movement().m_body.target.pitch = 0;
    movement().m_body.speed = deg2rad(g_rat->turn_speed);

    eye_fov = tpSE_Rat->fEyeFov;
    eye_range = tpSE_Rat->fEyeRange;
    SetfHealth(tpSE_Rat->get_health());
    m_fMinSpeed = tpSE_Rat->fMinSpeed;
    m_fMaxSpeed = tpSE_Rat->fMaxSpeed;
    m_fAttackSpeed = tpSE_Rat->fAttackSpeed;
    m_fMaxPursuitRadius = tpSE_Rat->fMaxPursuitRadius;
    m_fMaxHomeRadius = tpSE_Rat->fMaxHomeRadius;
    // morale
    m_fMoraleSuccessAttackQuant = tpSE_Rat->fMoraleSuccessAttackQuant;
    m_fMoraleDeathQuant = tpSE_Rat->fMoraleDeathQuant;
    m_fMoraleFearQuant = tpSE_Rat->fMoraleFearQuant;
    m_fMoraleRestoreQuant = tpSE_Rat->fMoraleRestoreQuant;
    m_dwMoraleRestoreTimeInterval = tpSE_Rat->u16MoraleRestoreTimeInterval;
    m_fMoraleMinValue = tpSE_Rat->fMoraleMinValue;
    m_fMoraleMaxValue = tpSE_Rat->fMoraleMaxValue;
    m_fMoraleNormalValue = tpSE_Rat->fMoraleNormalValue;
    // attack
    m_fHitPower = tpSE_Rat->fHitPower;
    m_dwHitInterval = tpSE_Rat->u16HitInterval;
    m_fAttackDistance = tpSE_Rat->fAttackDistance;
    m_fAttackAngle = tpSE_Rat->fAttackAngle / 180.f * PI;
    m_fAttackSuccessProbability = tpSE_Rat->fAttackSuccessProbability;

    m_current_graph_point = m_next_graph_point = ai_location().game_vertex_id();

    int iPointCount = (int)movement().locations().vertex_types().size();
    for (int j = 0; j < iPointCount; ++j)
        if (ai().game_graph().mask(movement().locations().vertex_types()[j].tMask,
                ai().game_graph().vertex(ai_location().game_vertex_id())->vertex_type()))
        {
            m_time_to_change_graph_point =
                Device.dwTimeGlobal + Random.randI(g_rat->stays_at_point.x, g_rat->stays_at_point.y);
            break;
        }

    //////////////////////////////////////////////////////////////////////////

    m_fSpeed = m_fCurSpeed = m_fMaxSpeed;

    if (g_Alive())
        m_tSpawnPosition.set(Level().seniority_holder().team(g_Team()).squad(g_Squad()).leader()->Position());
    else
        m_tSpawnPosition.set(Position());

    m_home_position.set(m_tSpawnPosition);
    m_tStateStack.push(m_eCurrentState = aiRatFreeActive);
    if (g_Alive())
        add_active_member(true);

    m_bStateChanged = true;
    ai_location().game_vertex(ai().cross_table().vertex(ai_location().level_vertex_id()).game_vertex_id());

    m_tHPB.x = -movement().m_body.current.yaw;
    m_tHPB.y = -movement().m_body.current.pitch;
    m_tHPB.z = 0;

    movement().enable_movement(false);

    load_animations();
    m_bite.learn(m_tRatAnimations.tNormal.tGlobal.tpaAttack[2], m_fAttackDistance);

    if (g_Alive())
        Level().seniority_holder().team(g_Team()).squad(g_Squad()).group(g_Group()).m_dwLastActionTime = 0;

    m_flags.set(FCanTake, FALSE);

    CInifile* m_spawn_ini = spawn_ini();

    if (!m_spawn_ini || !m_spawn_ini->section_exist("patrol") || !m_spawn_ini->line_exist("patrol", "way"))
    {
        m_walk_on_way = false;
    }
    else
    {
        m_walk_on_way = true;
    }

    if (m_walk_on_way)
    {
        m_current_way_point = 0;
        m_path = ai().patrol_paths().path(m_spawn_ini->r_string("patrol", "way"));
    }

    return (TRUE);
}

void CAI_Rat::net_Destroy()
{
    inherited::net_Destroy();
    CEatableItem::net_Destroy();
    monster_squad().remove_member(this);
}

void CAI_Rat::ChangeTeam(int team, int squad, int group)
{
    monster_squad().remove_member(this);
    inherited::ChangeTeam(team, squad, group);
    monster_squad().register_member(this);
}

// One that has no number yet takes the lead, and the leader numbers the pack anew when somebody joined or fell.
void CAI_Rat::number_pack(const Fvector& place)
{
    CMonsterSquad* const squad = monster_squad().get_squad(this);
    if (!squad)
        return;

    const bool numbered = squad->number_of(this);
    if (!numbered)
        squad->SetLeader(this);
    if (!squad->SquadActive() || squad->GetLeader() != this || (numbered && m_squad_count == squad->alive_count()))
        return;
    squad->number_by_distance(place);
    m_squad_count = squad->alive_count();
}

void CAI_Rat::net_Export(NET_Packet& P)
{
    export_state(P);
    export_game_vertex(P);
    CEatableItem::net_Export(P);
}

void CAI_Rat::CreateSkeleton()
{
    if (!Visual())
        return;
    CPhysicsElement* element = P_create_Element();
    Fobb box;
    box.m_rotate.identity();
    box.m_translate.set(g_rat_body->centre);
    box.m_halfsize.set(g_rat_body->half_size);
    element->add_Box(box);
    element->setDensity(m_phMass);
    element->SetMaterial(smart_cast<IKinematics*>(
        Visual())->LL_GetData(smart_cast<IKinematics*>(Visual())->LL_GetBoneRoot())
                             .game_mtl_idx);
    m_pPhysicsShell = P_create_Shell();
    m_pPhysicsShell->add_Element(element);
    m_pPhysicsShell->Activate(XFORM(), 0, XFORM());
    m_pPhysicsShell->set_PhysicsRefObject(this);
    if (!fsimilar(0.f, m_saved_impulse))
    {
        m_pPhysicsShell->applyHit(m_saved_hit_position, m_saved_hit_dir, m_saved_impulse, 0, m_saved_hit_type);
    }
}

void CAI_Rat::shedule_Update(u32 dt)
{
    const AiTrace::Update update(ID(), AiTrace::Work::Schedule);
    inherited::shedule_Update(dt);
}

void CAI_Rat::UpdateCL()
{
///////////////////////////////////////////////////////////////////////////////////////
    ///////////////////////////////////////////////////////////////////////////////////////

    if (!m_pPhysicsShell && !g_Alive())
        CreateSkeleton();

    if (!Useful())
    {
        const AiTrace::Update update(ID(), AiTrace::Work::Frame);
        // It eats with the same clip: only an attack hurts.
        if (g_Alive() && m_tAction == eRatActionAttackBegin)
            m_bite.look(m_played, memory().enemy().selected());
        else
            m_bite.drop();
        inherited::UpdateCL();
        Exec_Look(Device.fTimeDelta);

        number_pack(Position());
    }
    else
    {
        if (!H_Parent() && m_pPhysicsShell && m_pPhysicsShell->isActive())
            m_pPhysicsShell->InterpolateGlobalTransform(&XFORM());

        CPhysicsShellHolder::UpdateCL();
        CEatableItem::UpdateCL();
    }
}

void CAI_Rat::UpdatePositionAnimation(Fvector& position)
{
    Fmatrix l_tSavedTransform = XFORM();
    m_fTimeUpdateDelta = Device.fTimeDelta;
    move(m_bCanAdjustSpeed, m_bStraightForward);
    float y, p, b;
    XFORM().getHPB(y, p, b);
    position = Position();
    m_pose.show(-y, -p);
    XFORM() = l_tSavedTransform;

    if (!bfScriptAnimation())
        SelectAnimation(XFORM().k, Fvector().set(1, 0, 0), m_fSpeed);
}

void CAI_Rat::Hit(SHit* pHDS)
{
    if (!BeforeHit::mutant_takes(*this, *pHDS))
        return;

    inherited::Hit(pHDS);
    if (!m_pPhysicsShell)
    {
        m_saved_impulse = pHDS->impulse;
        m_saved_hit_dir.set(pHDS->dir);
        m_saved_hit_type = pHDS->hit_type;
        m_saved_hit_position.set(pHDS->p_in_bone_space);
    }
    else
    {
        CEatableItem::Hit(pHDS);
    }
}

void CAI_Rat::feel_touch_new(IGameObject* O) {}
/////////////////////////////////////
// Rat as eatable item
/////////////////////////////////////
void CAI_Rat::OnH_A_Chield()
{
    inherited::OnH_A_Chield();
    CEatableItem::OnH_A_Chield();
}

void CAI_Rat::OnH_B_Chield()
{
    setVisible(FALSE);
    setEnabled(FALSE);

    if (m_pPhysicsShell)
        m_pPhysicsShell->Deactivate();

    CEatableItem::OnH_B_Chield();
}

void CAI_Rat::OnH_B_Independent()
{
    CEatableItem::OnH_B_Independent(TRUE);
    inherited::OnH_B_Independent(TRUE);

    if (!Useful())
        return;

    setVisible(TRUE);
    setEnabled(TRUE);

    if (m_pPhysicsShell)
        activate_physic_shell();
}

void CAI_Rat::OnH_A_Independent()
{
    CEatableItem::OnH_A_Independent();
    inherited::OnH_A_Independent();
}

bool CAI_Rat::Useful() const
{
    if (!g_Alive())
    {
        return CEatableItem::Useful();
    }

    return false;
}

bool CAI_Rat::UsedAI_Locations() { return (TRUE); }

void CAI_Rat::create_physic_shell()
{
    // do not delete!!!
}

void CAI_Rat::setup_physic_shell()
{
    // do not delete!!!
}

void CAI_Rat::activate_physic_shell() { CEatableItem::activate_physic_shell(); }
void CAI_Rat::on_activate_physic_shell()
{
    IGameObject* object = smart_cast<IGameObject*>(H_Parent());
    R_ASSERT(object);
    XFORM().set(object->XFORM());
    inherited::activate_physic_shell();
}

float CAI_Rat::get_custom_pitch_speed(float def_speed)
{
    const RatPitch& pitch = *g_rat_pitch;
    if (fsimilar(m_fSpeed, 0.f))
        return deg2rad(pitch.standing);
    else if (fsimilar(m_fSpeed, m_fMinSpeed))
        return deg2rad(pitch.slow);
    else if (fsimilar(m_fSpeed, m_fMaxSpeed))
        return deg2rad(pitch.fast);
    else if (fsimilar(m_fSpeed, m_fAttackSpeed))
        return deg2rad(pitch.attack);

    xrDebug::Fatal(DEBUG_INFO, "Impossible RAT speed!");
    return deg2rad(pitch.attack);
}

bool CAI_Rat::renderable_ShadowReceive() { return TRUE; }
bool CAI_Rat::renderable_ShadowGenerate() { return FALSE; }
IFactoryObject* CAI_Rat::_construct()
{
    CCustomMonster::_construct();
    CEatableItem::_construct();
    return (this);
}
