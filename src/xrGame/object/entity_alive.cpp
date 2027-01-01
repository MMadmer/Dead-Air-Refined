#include "pch_script.h"
#include "object/entity_alive.h"
#include "xrPhysics/PhysicsShell.h"
#include "xrMaterialSystem/GameMtlLib.h"
#include "object/PHMovementControl.h"
#include "base/Wound.h"
#include "base/xrMessages.h"
#include "object/Level.h"
#include "Include/xrRender/Kinematics.h"
#include "Include/xrRender/KinematicsAnimated.h"
#include "object/relation_registry.h"
#include "base/factions.h"
#include "object/EntityCondition.h"
#include "object/script_game_object.h"
#include "base/Hit.h"
#include "object/CharacterPhysicsSupport.h"
#include "xrScriptEngine/script_callback_ex.h"
#include "xrEngine/game_object_space.h"
#include "object/material_manager.h"
#include "object/seats/Seat.h"
#include "object/damage_manager.h"
#include "base/game_event.h"
#include "base/hit_immunity.h"
#include "object/ParticlesPlayer.h"
#include "object/PHSoundPlayer.h"
#include "object/PhysicsShellHolder.h"
#include "object/seats/SeatDef.h"
#include "xrCDB/xr_area.h"
#include "xrCDB/xr_collide_defs.h"
#include "xrEngine/IGame_Level.h"
#include "xrPhysics/PHSynchronize.h"
#include "alife/xrServer_Object_Base.h"
#include "xrCore/Tuning.h"

#define BLOOD_MARKS_SECT "bloody_marks"

namespace
{
struct DeadOne
{
    float followed_as_farther;
    u32 in_use;

    void Read(const Tuning::Section& in)
    {
        in(followed_as_farther, "followed_as_farther", EPS_L);
        in(in_use, "in_use");
    }
};
const Tuning::Table<DeadOne> g_dead_one{"engine_dead_bodies"};

float roll_within(const Fvector2& between) { return ::Random.randF(between.x, between.y); }
} // namespace

//отметки крови на стенах
FactoryPtr<IWallMarkArray>* CEntityAlive::m_pBloodMarksVector = nullptr;
float CEntityAlive::m_fBloodMarkSizeMin = 0.f;
float CEntityAlive::m_fBloodMarkSizeMax = 0.f;
float CEntityAlive::m_fBloodMarkDistance = 0.f;
float CEntityAlive::m_fNominalHit = 0.f;

//капание крови
FactoryPtr<IWallMarkArray>* CEntityAlive::m_pBloodDropsVector = nullptr;
float CEntityAlive::m_fStartBloodWoundSize = 0.f;
float CEntityAlive::m_fStopBloodWoundSize = 0.f;
float CEntityAlive::m_fBloodDropSize = 0.f;

//минимальный размер ожега, после которого горят партиклы
//минимальное время горения
u32 CEntityAlive::m_dwMinBurnTime = 0;
//размер раны, чтоб запустить партиклы
float CEntityAlive::m_fStartBurnWoundSize = 0.f;
//размер раны, чтоб остановить партиклы
float CEntityAlive::m_fStopBurnWoundSize = 0.f;

STR_VECTOR* CEntityAlive::m_pFireParticlesVector = nullptr;

/////////////////////////////////////////////
// CEntityAlive
/////////////////////////////////////////////
CEntityAlive::CEntityAlive()
    : m_bMobility(false), m_fAccuracy(0), m_fIntelligence(0),
      m_entity_condition(nullptr), m_ef_creature_type(0)
{
    m_ef_weapon_type = u32(-1);
    m_ef_detector_type = u32(-1);
    b_eating = false;
    m_is_agresive = false;
    m_is_start_attack = false;
    m_use_timeout = g_dead_one->in_use;
    m_used_time = Device.dwTimeGlobal;

    m_material_manager = nullptr;
}

CEntityAlive::~CEntityAlive()
{
    xr_delete(m_material_manager);
}

void CEntityAlive::Load(LPCSTR section)
{
    CEntity::Load(section);
    conditions().LoadCondition(section);
    conditions().LoadImmunities(pSettings->r_string(section, "immunities_sect"), pSettings);

    m_fFood = g_living_body->food * pSettings->r_float(section, "ph_mass");

    // bloody wallmarks
    if (!m_pBloodMarksVector)
        LoadBloodyWallmarks(BLOOD_MARKS_SECT);

    if (!m_pFireParticlesVector)
        LoadFireParticles("entity_fire_particles");

    //биолог. вид к торому принадлежит монстр или персонаж
    m_monster_community = monster_community(pSettings->r_string(section, "species"));
}

void CEntityAlive::LoadBloodyWallmarks(LPCSTR section)
{
    VERIFY(!m_pBloodMarksVector);
    VERIFY(!m_pBloodDropsVector);
    m_pBloodMarksVector = xr_new<FactoryPtr<IWallMarkArray>>();
    m_pBloodDropsVector = xr_new<FactoryPtr<IWallMarkArray>>();

    //кровавые отметки на стенах
    string256 tmp;
    LPCSTR wallmarks_name = pSettings->r_string(section, "wallmarks");

    int cnt = _GetItemCount(wallmarks_name);

    for (int k = 0; k < cnt; ++k)
        (*m_pBloodMarksVector)->AppendMark(_GetItem(wallmarks_name, k, tmp));

    m_fBloodMarkSizeMin = pSettings->r_float(section, "min_size");
    m_fBloodMarkSizeMax = pSettings->r_float(section, "max_size");
    m_fBloodMarkDistance = pSettings->r_float(section, "dist");
    m_fNominalHit = pSettings->r_float(section, "nominal_hit");

    //капли крови с открытых ран
    wallmarks_name = pSettings->r_string(section, "blood_drops");
    cnt = _GetItemCount(wallmarks_name);

    for (int k = 0; k < cnt; ++k)
        (*m_pBloodDropsVector)->AppendMark(_GetItem(wallmarks_name, k, tmp));

    m_fStartBloodWoundSize = pSettings->r_float(section, "start_blood_size");
    m_fStopBloodWoundSize = pSettings->r_float(section, "stop_blood_size");
    m_fBloodDropSize = pSettings->r_float(section, "blood_drop_size");
}

void CEntityAlive::UnloadBloodyWallmarks()
{
    if (m_pBloodMarksVector)
    {
        xr_delete(m_pBloodMarksVector);
    }
    if (m_pBloodDropsVector)
    {
        xr_delete(m_pBloodDropsVector);
    }
}

void CEntityAlive::LoadFireParticles(LPCSTR section)
{
    m_pFireParticlesVector = xr_new<STR_VECTOR>();

    string256 tmp;
    LPCSTR particles_name = pSettings->r_string(section, "fire_particles");

    int cnt = _GetItemCount(particles_name);

    shared_str s;
    for (int k = 0; k < cnt; ++k)
    {
        s = _GetItem(particles_name, k, tmp);
        m_pFireParticlesVector->push_back(s);
    }

    m_fStartBurnWoundSize = pSettings->r_float(section, "start_burn_size");
    m_fStopBurnWoundSize = pSettings->r_float(section, "stop_burn_size");

    m_dwMinBurnTime = pSettings->r_u32(section, "min_burn_time");
}

void CEntityAlive::UnloadFireParticles()
{
    if (m_pFireParticlesVector)
    {
        m_pFireParticlesVector->clear();
        xr_delete(m_pFireParticlesVector);
    }
}

void CEntityAlive::reinit()
{
    CEntity::reinit();

    m_fAccuracy = g_living_body->accuracy;
    m_fIntelligence = g_living_body->intelligence;
}

void CEntityAlive::reload(LPCSTR section)
{
    CEntity::reload(section);

    m_ef_creature_type = pSettings->r_u32(section, "ef_creature_type");
    m_ef_weapon_type = READ_IF_EXISTS(pSettings, r_u32, section, "ef_weapon_type", u32(-1));
    m_ef_detector_type = READ_IF_EXISTS(pSettings, r_u32, section, "ef_detector_type", u32(-1));

    m_fFood = g_living_body->food * pSettings->r_float(section, "ph_mass");
}

// Nobody looks at a body out of the picture: it is followed as if it lay farther.
float CEntityAlive::shedule_Scale() const
{
    const float scale = inherited::shedule_Scale();
    return AlreadyDie() && !InPicture() ? scale * g_dead_one->followed_as_farther : scale;
}

void CEntityAlive::shedule_Update(u32 dt)
{
    inherited::shedule_Update(dt);

    // condition update with the game time pass
    conditions().UpdateConditionTime();
    conditions().UpdateCondition();
    //Обновление партиклов огня
    UpdateFireParticles();
    //капли крови
    UpdateBloodDrops();
    //обновить раны
    conditions().UpdateWounds();

    //убить сущность
    if (!g_Alive() && !AlreadyDie())
    {
        if (conditions().GetWhoHitLastTime())
        {
            //			Msg			("%6d : KillEntity from CEntityAlive (using who hit last time) for object
            //%s",Device.dwTimeGlobal,*cName());
            KillEntity(conditions().GetWhoHitLastTimeID());
        }
        else
        {
            KillEntity(ID());
        }
    }
}

bool CEntityAlive::net_Spawn(CSE_Abstract* DC)
{
    //установить команду в соответствии с community

    conditions().reinit();
    inherited::net_Spawn(DC);
    if (!g_Alive())
        Level().m_Carrion.add(*this);

    m_dripping.clear();
    m_burning.clear();

    //добавить кровь и огонь на партиклы, если нужно
    for (CWound& wound : conditions().wounds())
    {
        StartFireParticles(wound);
        StartBloodDrops(wound);
    }

    return (TRUE);
}

void CEntityAlive::net_Destroy()
{
    const Seat* const seat = m_sitting.seat();
    m_sitting.drop();
    Level().m_Carrion.remove(*this);
    inherited::net_Destroy();
    // Once the level finds him by his id no more: he is awaited like anybody who is not there yet.
    if (seat)
        seat->seats().await(*seat, ID());
}
void CEntityAlive::HitImpulse(float /**amount**/, Fvector& /**vWorldDir**/, Fvector& /**vLocalDir**/)
{
}

void CEntityAlive::Hit(SHit* pHDS)
{
    SHit HDS = *pHDS;
    //-------------------------------------------------------------------
    if (HDS.hit_type == ALife::eHitTypeWound_2)
        HDS.hit_type = ALife::eHitTypeWound;
    //-------------------------------------------------------------------
    CDamageManager::HitScale(
        HDS.boneID, conditions().hit_bone_scale(), conditions().wound_bone_scale(), pHDS->aim_bullet);

    //изменить состояние, перед тем как родительский класс обработает хит
    CWound* pWound = conditions().ConditionHit(&HDS);

    if (pWound)
    {
        if (ALife::eHitTypeBurn == HDS.hit_type || ALife::eHitTypeLightBurn == HDS.hit_type)
            StartFireParticles(*pWound);
        else if (ALife::eHitTypeWound == HDS.hit_type || ALife::eHitTypeFireWound == HDS.hit_type)
            StartBloodDrops(*pWound);
    }

    const bool createsBloodWallmark = HDS.hit_type == ALife::eHitTypeWound ||
        HDS.hit_type == ALife::eHitTypeFireWound || HDS.hit_type == ALife::eHitTypeStrike ||
        HDS.hit_type == ALife::eHitTypeExplosion;
    if (createsBloodWallmark && !IsGhost())
    {
        //добавить кровь на стены
        BloodyWallmarks(HDS.damage(), HDS.dir, HDS.bone(), HDS.p_in_bone_space);
    }

    //-------------------------------------------
    conditions().SetConditionDeltaTime(0);
    //-------------------------------------------
    inherited::Hit(&HDS);

    if (g_Alive())
    {
        CEntityAlive* EA = smart_cast<CEntityAlive*>(HDS.who);
        if (EA && EA->g_Alive() && EA->ID() != ID())
        {
            RELATION_REGISTRY::FightRegister(EA->ID(), ID());
            RELATION_REGISTRY().Action(EA, this, RELATION_REGISTRY::ATTACK);
        }
    }
}

bool CEntityAlive::can_sit() const { return character_physics_support() && g_Alive() && !m_pPhysicsShell; }

void CEntityAlive::TakeHit(SHit& hit)
{
    if (const Seat* const seat = m_sitting.seat())
        hit.power *= seat->def().damage_share;
    // Before the armour and the health have their say: what tears a body is the force itself.
    if (CCharacterPhysicsSupport* const body = character_physics_support(); body && !IsGhost())
        body->Strain(hit);
    inherited::TakeHit(hit);
}

void CEntityAlive::sat_down(Seat& /*seat*/)
{
    if (CPHMovementControl* const body = character_physics_support()->movement(); body->CharacterExist())
        body->DestroyCharacter();
}

void CEntityAlive::got_up(Seat& /*seat*/, const Fvector& feet, const Fvector& velocity)
{
    XFORM().rotateY(-XFORM().k.getH());
    XFORM().c = feet;

    character_physics_support()->CreateCharacter();
    CPHMovementControl& body = *character_physics_support()->movement();
    body.ActivateBox(0);
    body.SetVelocity(velocity);
}

void CEntityAlive::seat_pose_changed(Seat& seat)
{
    IKinematicsAnimated* const model = smart_cast<IKinematicsAnimated*>(Visual());
    if (const MotionID pose = seat.pose(*model))
        model->PlayCycle(pose);
}

void CEntityAlive::Die(IGameObject* who)
{
    m_sitting.leave(SeatManner::Forced);
    RELATION_REGISTRY().Action(smart_cast<CEntityAlive*>(who), this, RELATION_REGISTRY::KILL);
    inherited::Die(who);
    Level().m_Carrion.add(*this);

    const CGameObject* who_object = smart_cast<const CGameObject*>(who);
    if (const auto& listener = callback(GameObject::eDeath))
        listener(lua_game_object(), who_object ? who_object->lua_game_object() : nullptr);

    if (!getDestroy())
    {
        Level().Post({ GE_ASSIGN_KILLER, ID(), GameEvent::Object{ who->ID() } });
    }

    // disable react to sound
    ISpatial* self = smart_cast<ISpatial*>(this);
    if (self)
        self->GetSpatialData().type &= ~STYPE_REACTTOSOUND;
    if (character_physics_support())
        character_physics_support()->in_Die();
}

//вывзывает при подсчете хита
float CEntityAlive::CalcCondition(float /**hit**/)
{
    conditions().UpdateCondition();

    // dont call inherited::CalcCondition it will be meaningless
    return conditions().GetHealthLost(); //*100.f;
}

///////////////////////////////////////////////////////////////////////
u16 CEntityAlive::PHGetSyncItemsNumber() { return character_physics_support()->PHGetSyncItemsNumber(); }
CPHSynchronize* CEntityAlive::PHGetSyncItem(u16 item) { return character_physics_support()->PHGetSyncItem(item); }
//////////////////////////////////////////////////////////////////////

//добавление кровавых отметок на стенах, после получения хита
void CEntityAlive::BloodyWallmarks(float P, const Fvector& dir, s16 element, const Fvector& position_in_object_space)
{
    if (BI_NONE == (u16)element)
        return;

    //вычислить координаты попадания
    IKinematics* V = smart_cast<IKinematics*>(Visual());

    Fvector start_pos = position_in_object_space;
    if (V)
    {
        Fmatrix& m_bone = (V->LL_GetBoneInstance(u16(element))).mTransform;
        m_bone.transform_tiny(start_pos);
    }
    XFORM().transform_tiny(start_pos);

    float small_entity = 1.f;
    if (Radius() < g_wounds->small_body)
        small_entity = g_wounds->small_mark;

    float wallmark_size = m_fBloodMarkSizeMax;
    wallmark_size *= (P / m_fNominalHit);
    wallmark_size *= small_entity;
    clamp(wallmark_size, m_fBloodMarkSizeMin, m_fBloodMarkSizeMax);

    MarkBlood(this, dir, start_pos, wallmark_size);
}

void CEntityAlive::MarkBlood(
    IGameObject* const from, const Fvector& dir, const Fvector& start, const float size, const bool drop)
{
    VERIFY(m_pBloodMarksVector && m_pBloodDropsVector);
    CObjectSpace& space = Level().ObjectSpace;
    collide::rq_result result;
    if (!space.RayPick(start, dir, m_fBloodMarkDistance, collide::rqtBoth, result, from))
        return;

    IWallMarkArray* const marks = &**(drop ? m_pBloodDropsVector : m_pBloodMarksVector);
    const auto takes_blood = [](u16 material)
    {
        const SGameMtl* mtl = GMLib.GetMaterialByIdx(material);
        return mtl && mtl->Flags.is(SGameMtl::flBloodmark);
    };

    // A thing takes the mark where its skin is, a creature takes none.
    if (IGameObject* object = result.O)
    {
        IKinematics* model = object->cast_entity_alive() ? nullptr : PKinematics(object->Visual());
        if (model && takes_blood(model->LL_GetData(u16(result.element)).game_mtl_idx))
            GEnv.Render->add_SkeletonWallmark(&object->XFORM(), model, marks, start, dir, size);
        return;
    }

    CDB::TRI* triangle = space.GetStaticTris() + result.element;
    if (takes_blood(u16(triangle->face.material)))
        GEnv.Render->add_StaticWallmark(
            marks, Fvector().mad(start, dir, result.range), size, triangle, space.GetStaticVerts());
}

void CEntityAlive::StainWithBlood(IGameObject& body, const Fvector& dir, const Fvector& start, const float size)
{
    if (IKinematics* const model = PKinematics(body.Visual()))
        GEnv.Render->add_SkeletonWallmark(&body.XFORM(), model, &**m_pBloodMarksVector, start, dir, size);
}

void CEntityAlive::StartFireParticles(CWound& wound)
{
    if (wound.TypeSize(ALife::eHitTypeBurn) <= m_fStartBurnWoundSize)
        return;
    if (std::ranges::find(m_burning, wound.GetBoneNum()) == m_burning.end())
        m_burning.push_back(wound.GetBoneNum());

    IKinematics* V = smart_cast<IKinematics*>(Visual());

    const u16 particle_bone = CParticlesPlayer::GetNearestBone(V, wound.GetBoneNum());
    wound.SetParticleBoneNum(particle_bone);
    wound.SetParticleName(::Random.pick(*m_pFireParticlesVector));

    const u32 burn_time = u32(float(m_dwMinBurnTime) * roll_within(g_wounds->burns));
    if (BI_NONE != particle_bone)
        CParticlesPlayer::StartParticles(
            wound.GetParticleName(), particle_bone, Fvector().set(0, 1, 0), ID(), burn_time, false);
    else
        CParticlesPlayer::StartParticles(wound.GetParticleName(), Fvector().set(0, 1, 0), ID(), burn_time, false);
}

void CEntityAlive::UpdateFireParticles()
{
    std::erase_if(m_burning,
        [&](const u16 bone)
        {
            const CWound* const wound = conditions().WoundOf(bone);
            if (!wound)
                return true;
            const float burn_size = wound->TypeSize(ALife::eHitTypeBurn);
            if (!wound->GetDestroy() && !(burn_size > 0 && (burn_size < m_fStopBurnWoundSize || !g_Alive())))
                return false;
            CParticlesPlayer::AutoStopParticles(wound->GetParticleName(), wound->GetParticleBoneNum(),
                u32(float(m_dwMinBurnTime) * roll_within(g_wounds->burns)));
            return true;
        });
}

ALife::ERelationType CEntityAlive::tfGetRelationType(const CEntityAlive* tpEntityAlive) const
{
    const int relation = factions().monsters.relation(m_monster_community, tpEntityAlive->m_monster_community);

    switch (relation)
    {
    case 1: return (ALife::eRelationTypeFriend); break;
    case 0: return (ALife::eRelationTypeNeutral); break;
    case -1: return (ALife::eRelationTypeEnemy); break;
    case -2: return (ALife::eRelationTypeWorstEnemy); break;

    default: return (ALife::eRelationTypeDummy); break;
    }
};

bool CEntityAlive::is_relation_enemy(const CEntityAlive* tpEntityAlive) const
{
    return ((tfGetRelationType(tpEntityAlive) == ALife::eRelationTypeEnemy) ||
        (tfGetRelationType(tpEntityAlive) == ALife::eRelationTypeWorstEnemy));
}

void CEntityAlive::StartBloodDrops(CWound& wound)
{
    if (wound.BloodSize() <= m_fStartBloodWoundSize ||
        std::ranges::find(m_dripping, wound.GetBoneNum()) != m_dripping.end())
        return;
    m_dripping.push_back(wound.GetBoneNum());
    wound.m_fDropTime = 0.f;
}

void CEntityAlive::UpdateBloodDrops()
{
    static float m_fBloodDropTimeMax = pSettings->r_float(BLOOD_MARKS_SECT, "blood_drop_time_max");
    static float m_fBloodDropTimeMin = pSettings->r_float(BLOOD_MARKS_SECT, "blood_drop_time_min");

    if (!g_Alive())
        m_dripping.clear();

    std::erase_if(m_dripping,
        [&](const u16 bone)
        {
            CWound* const wound = conditions().WoundOf(bone);
            if (!wound || wound->GetDestroy() || wound->BloodSize() < m_fStopBloodWoundSize)
                return true;
            if (wound->m_fDropTime >= Device.fTimeGlobal)
                return false;

            const float size_k = std::min(wound->BloodSize() - m_fStopBloodWoundSize, 1.f);
            wound->m_fDropTime = Device.fTimeGlobal +
                (m_fBloodDropTimeMax - (m_fBloodDropTimeMax - m_fBloodDropTimeMin) * size_k) * roll_within(g_wounds->drips);
            VERIFY(m_pBloodDropsVector);
            if (bone != BI_NONE)
            {
                Fvector pos;
                Fvector pos_distort;
                pos_distort.random_dir();
                pos_distort.mul(g_wounds->drips_around);
                CParticlesPlayer::GetBonePos(this, bone, Fvector().set(0, 0, 0), pos);
                pos.add(pos_distort);
                MarkBlood(this, Fvector().set(0.f, -1.f, 0.f), pos, m_fBloodDropSize, true);
            }
            return false;
        });
}

void CEntityAlive::save(NET_Packet& output_packet)
{
    inherited::save(output_packet);
    conditions().save(output_packet);
}

void CEntityAlive::load(IReader& input_packet)
{
    inherited::load(input_packet);
    conditions().load(input_packet);
}

bool CEntityAlive::net_SaveRelevant() { return (TRUE); }
CEntityConditionSimple* CEntityAlive::create_entity_condition(CEntityConditionSimple* ec)
{
    if (!ec)
        m_entity_condition = xr_new<CEntityCondition>(this);
    else
        m_entity_condition = smart_cast<CEntityCondition*>(ec);

    return (inherited::create_entity_condition(m_entity_condition));
}

float CEntityAlive::SetfRadiation(float value)
{
    conditions().SetRadiation(value / 100.f);
    return value;
}
float CEntityAlive::g_Radiation() const { return conditions().GetRadiation() * 100.f; }
IFactoryObject* CEntityAlive::_construct()
{
    inherited::_construct();
    if (character_physics_support())
        m_material_manager = xr_new<CMaterialManager>(this, character_physics_support()->movement());
    return (this);
}

u32 CEntityAlive::ef_creature_type() const { return (m_ef_creature_type); }
u32 CEntityAlive::ef_weapon_type() const
{
    VERIFY(m_ef_weapon_type != u32(-1));
    return (m_ef_weapon_type);
}

u32 CEntityAlive::ef_detector_type() const
{
    VERIFY(m_ef_detector_type != u32(-1));
    return (m_ef_detector_type);
}
void CEntityAlive::PHGetLinearVell(Fvector& velocity)
{
    if (character_physics_support())
    {
        character_physics_support()->PHGetLinearVell(velocity);
    }
    else
        inherited::PHGetLinearVell(velocity);
}

void CEntityAlive::set_lock_corpse(bool b_l_corpse)
{
    if (b_eating && !b_l_corpse)
    {
        m_used_time = Device.dwTimeGlobal;
    }
    b_eating = b_l_corpse;
}

bool CEntityAlive::is_locked_corpse()
{
    if (!b_eating)
    {
        if (m_used_time + m_use_timeout > Device.dwTimeGlobal)
        {
            return true;
        }
    }
    return b_eating;
}

CIKLimbsController* CEntityAlive::character_ik_controller()
{
    if (character_physics_support())
    {
        return character_physics_support()->ik_controller();
    }
    else
    {
        return nullptr;
    }
}

CPHSoundPlayer* CEntityAlive::ph_sound_player()
{
    CCharacterPhysicsSupport* support = character_physics_support();
    return support ? support->ph_sound_player() : inherited::ph_sound_player();
}

ICollisionHitCallback* CEntityAlive::get_collision_hit_callback()
{
    CCharacterPhysicsSupport* cs = character_physics_support();
    if (cs)
        return cs->get_collision_hit_callback();
    else
        return nullptr;
}

void CEntityAlive::set_collision_hit_callback(ICollisionHitCallback* cc)
{
    CCharacterPhysicsSupport* cs = character_physics_support();
    if (cs)
        cs->set_collision_hit_callback(cc);
}

Fvector CEntityAlive::predict_position(const float& time_to_check) const { return (Position()); }
Fvector CEntityAlive::target_position() const { return (Position()); }
void CEntityAlive::create_anim_mov_ctrl(const BlendRef& b, Fmatrix* start_pose, bool local_animation)
{
    const bool goes_on = animation_movement_controlled();
    inherited::create_anim_mov_ctrl(b, start_pose, local_animation);
    if (CCharacterPhysicsSupport* const cs = character_physics_support(); cs && !goes_on)
        cs->movement()->DisableCharacter();
}
