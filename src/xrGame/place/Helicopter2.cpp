#include "pch_script.h"
#include "place/helicopter.h"
#include "object/carried_sounds.h"
#include "alife/saved_value.h"

#include "object/script_game_object.h"
#include "object/GameObject.h"
#include "Include/xrRender/Kinematics.h"

#include "xrScriptEngine/script_callback_ex.h"
#include "creature/ai/stalker/ai_stalker.h"
#include "place/broken_things.h"
#include "place/CustomZone.h"
#include "xrPhysics/MathUtils.h"

#include "player/Actor.h"
#include "level/physics_game.h"
#include "base/combat/WeaponStats.h"
#include "object/Entity.h"
#include "item/Explosive.h"
#include "creature/flight.h"
#include "base/Hit.h"
#include "base/hit_immunity.h"
#include "object/Level.h"
#include "object/light_fixture.h"
#include "object/ParticlesObject.h"
#include "object/PHDestroyable.h"
#include "object/PhysicsShellHolder.h"
#include "object/ShootingObject.h"
#include "base/weapon_def.h"
#include "xrCDB/xr_area.h"
#include "xrCDB/xr_collide_defs.h"
#include "xrCore/Tuning.h"
#include "xrEngine/IGame_Level.h"
#include "xrEngine/xr_object_list.h"
#include "xrNav/FlightBody.h"
#include "xrSound/SoundEvent.h"

namespace
{
// configs\engine\helicopter.ltx
struct HelicopterBody
{
    float wreck_at, bone_hit, smoke_speed, ground_within;

    void Read(const Tuning::Section& in)
    {
        in(wreck_at, "wreck_at");
        in(bone_hit, "bone_hit");
        in(smoke_speed, "smoke_speed");
        in(ground_within, "ground_within");
    }
};
const Tuning::Table<HelicopterBody> g_helicopter_body{"engine_helicopter_body"};
} // namespace

bool CHelicopter::isObjectVisible(IGameObject* O)
{
    Fvector dir_to_object;
    Fvector to_point;
    O->Center(to_point);
    Fvector from_point = XFORM().c;
    dir_to_object.sub(to_point, from_point).normalize_safe();
    float ray_length = from_point.distance_to(to_point);

    BOOL res = Level().ObjectSpace.RayTest(from_point, dir_to_object, ray_length, collide::rqtStatic, nullptr, nullptr);

    return !res;
}

bool CHelicopter::isVisible(CScriptGameObject* O) { return isObjectVisible(&O->object()); }
void CHelicopter::TurnLighting(bool bOn) { m_searchlight.set(bOn); }
void CHelicopter::TurnEngineSound(bool bOn)
{
    if (bOn)
        m_engineSound.set_volume(1.0f);
    else
        m_engineSound.set_volume(0.0f);
}

void CHelicopter::StartFlame()
{
    if (m_pParticle)
        return;
    m_pParticle = CParticlesObject::Create(m_smoke_particle.c_str(), FALSE);

    Fvector zero_vector;
    zero_vector.set(0.f, 0.f, 0.f);
    m_pParticle->UpdateParent(m_particleXFORM, zero_vector);
    m_pParticle->Play(false);
    m_flame_started = true;
}

void CHelicopter::UpdateHeliParticles()
{
    IKinematics* K = smart_cast<IKinematics*>(Visual());
    m_particleXFORM = K->LL_GetTransform(m_smoke_bone);
    m_particleXFORM.mulA_43(XFORM());

    if (m_pParticle)
    {
        Fvector vel;

        Fvector last_pos = PositionStack.back().vPosition;
        vel.sub(Position(), last_pos);
        vel.mul(g_helicopter_body->smoke_speed);

        m_pParticle->UpdateParent(m_particleXFORM, vel);
    }
}
void CHelicopter::ExplodeHelicopter()
{
    m_ready_explode = false;
    m_exploded = true;
    if (m_pParticle)
    {
        m_pParticle->Stop();
        CParticlesObject::Destroy(m_pParticle);
    }
    if (CPHDestroyable::CanDestroy())
        CPHDestroyable::Destroy(ID(), g_broken_things->piece.c_str());

    CExplosive::SetInitiator(ID());
    CExplosive::GenExplodeEvent(Position(), Fvector().set(0.f, 1.f, 0.f));
    m_brokenSound.stop();
    PlayExplosionSound();
}

void CHelicopter::SetDestPosition(Fvector* pos)
{
    m_movement.SetDestPosition(*pos);
    if (bDebug)
        Msg("---SetDestPosition %f %f %f", pos->x, pos->y, pos->z);
}

float CHelicopter::GetDistanceToDestPosition() { return m_movement.GetDistanceToDestPosition(); }
void CHelicopter::UnSetEnemy() { m_enemy.type = eEnemyNone; }
void CHelicopter::SetEnemy(CScriptGameObject* e)
{
    m_enemy.type = eEnemyEntity;
    m_enemy.destEnemyID = e->ID();
}

void CHelicopter::SetEnemy(Fvector* pos)
{
    m_enemy.type = eEnemyPoint;
    m_enemy.destEnemyPos = *pos;
}

float CHelicopter::GetCurrVelocity() { return m_flight.speed(); }
void CHelicopter::SetMaxVelocity(float v) { m_flight.body.model.fastest = v; }
float CHelicopter::GetMaxVelocity() { return m_flight.body.model.fastest; }
//////////////////////Start By JoHnY///////////////////////
void CHelicopter::SetLinearAcc(float LAcc_fw, float LAcc_bw)
{
    m_flight.body.model.thrust = LAcc_fw; //ускорение разгона
    m_flight.body.model.brake = LAcc_bw; //ускорение торможения
}
//////////////////////End By JoHnY/////////////////////////
void CHelicopter::SetSpeedInDestPoint(float sp)
{
    m_movement.speedInDestPoint = sp;
    if (bDebug)
        Msg("---SetSpeedInDestPoint %f", sp);
}

float CHelicopter::GetSpeedInDestPoint(float sp) { return m_movement.GetSpeedInDestPoint(); }
void CHelicopter::SetOnPointRangeDist(float d)
{
    m_movement.onPointRangeDist = d;
    if (bDebug)
        Msg("---SetOnPointRangeDist %f", d);
}

float CHelicopter::GetOnPointRangeDist() { return m_movement.onPointRangeDist; }
float CHelicopter::GetRealAltitude()
{
    collide::rq_result cR;
    Fvector down_dir;

    down_dir.set(0.0f, -1.0f, 0.0f);

    Level().ObjectSpace.RayPick(XFORM().c, down_dir, g_helicopter_body->ground_within, collide::rqtStatic, cR, nullptr);

    return cR.range;
}

void CHelicopter::Hit(SHit* pHDS)
{

    if (GetfHealth() < g_helicopter_body->wreck_at)
        return;

    if (state() == CHelicopter::eDead)
        return;

    if (pHDS->who == this)
        return;

    bonesIt It = m_hitBones.find(pHDS->bone());
    if (It != m_hitBones.end() && pHDS->hit_type == ALife::eHitTypeFireWound)
    {
        float curHealth = GetfHealth();
        curHealth -= pHDS->damage() * It->second * g_helicopter_body->bone_hit;
        SetfHealth(curHealth);
    }
    else
    {
        float hit_power = pHDS->damage();
        hit_power = AffectHit(hit_power, pHDS->hit_type);

        SetfHealth(GetfHealth() - hit_power);
    };
    if (pHDS->who &&
        (smart_cast<CActor*>(pHDS->who) || smart_cast<CAI_Stalker*>(pHDS->who) || smart_cast<CCustomZone*>(pHDS->who)))
    {
        callback(GameObject::eHelicopterOnHit)(pHDS->damage(), pHDS->impulse, pHDS->hit_type, pHDS->who->ID());
    }

    CPHDestroyable::SetFatalHit(*pHDS);
}

void CHelicopter::PHHit(SHit& H)
{
    if (!g_Alive())
        inherited::PHHit(H);
}


static void on_wreck_contact(const SPHContactEvent& contact)
{
    CHelicopter* helicopter = smart_cast<CHelicopter*>(contact.own.holder);
    if (helicopter && !helicopter->m_exploded)
        helicopter->m_ready_explode = true;
}

void CHelicopter::DieHelicopter()
{
    if (state() == CHelicopter::eDead)
        return;
    CEntity::Die(nullptr);

    m_engineSound.stop();

    m_brokenSound.create(pSettings->r_string(cNameSect().c_str(), "broken_snd"), st_Effect, sg_SourceType);
    m_brokenSound.play_at_pos(nullptr, XFORM().c, sm_Looped);
    carry_sound(m_brokenSound, *this);

    IKinematics* K = smart_cast<IKinematics*>(Visual());
    if (true /*!PPhysicsShell()*/)
    {
        string256 I;
        LPCSTR bone;

        u16 bone_id;
        for (u32 i = 0, n = _GetItemCount(m_death_bones_to_hide.c_str()); i < n; ++i)
        {
            bone = _GetItem(m_death_bones_to_hide.c_str(), i, I);
            bone_id = K->LL_BoneID(bone);
            K->LL_SetBoneVisible(bone_id, FALSE, TRUE);
        }

        /// PPhysicsShell()=P_build_Shell	(this,false);
        PPhysicsShell()->EnabledCallbacks(TRUE);
        PPhysicsShell()->change_contact_rules([](SPHContactRules& rules) {
            rules.ghost = false;
            rules.all_obstacles = true;
        });
        PPhysicsShell()->add_ContactEvent(on_wreck_contact);
        PPhysicsShell()->set_ContactCallback(ContactShotMark);
    }
    Fvector lin_vel;

    Fvector prev_pos = PositionStack.front().vPosition;
    lin_vel.sub(XFORM().c, prev_pos);

    if (Device.dwTimeGlobal != PositionStack.front().dwTime)
        lin_vel.div((Device.dwTimeGlobal - PositionStack.front().dwTime) / 1000.0f);

    lin_vel.mul(m_death_lin_vel_k);
    PPhysicsShell()->set_LinearVel(lin_vel);
    PPhysicsShell()->set_AngularVel(m_death_ang_vel);
    PPhysicsShell()->Enable();
    K->CalculateBones_Invalidate();
    K->CalculateBones(TRUE);
    setState(CHelicopter::eDead);
    m_engineSound.stop();
    processing_deactivate();
    m_dead = true;
}

void SHeliEnemy::Load(LPCSTR section)
{
    fire_trail_length_des = pSettings->r_float(section, "fire_trail_length");
    bUseFireTrail = !!pSettings->r_bool(section, "use_fire_trail");
}

void SHeliEnemy::reinit()
{
    type = eEnemyNone;
    destEnemyPos.set(0.0f, 0.0f, 0.0f);
    destEnemyID = u16(-1);
    fStartFireTime = -1.0f;
}

void SHeliEnemy::Update()
{
    switch (type)
    {
    case eEnemyNone:
    case eEnemyPoint: break;
    case eEnemyEntity:
    {
        IGameObject* O = Level().Objects.net_Find(destEnemyID);
        if (O)
            O->Center(destEnemyPos);
        else
            type = eEnemyNone;
    }
    break;
    default: NODEFAULT;
    };
}

void SHeliEnemy::save(NET_Packet& output_packet)
{
    output_packet.w_s16((s16)type);
    output_packet.w_vec3(destEnemyPos);
    output_packet.w_u16(destEnemyID);

    output_packet.w_float(fire_trail_length_des);
    output_packet.w_u8(bUseFireTrail ? 1 : 0);
}

void SHeliEnemy::load(IReader& input_packet)
{
    type = saved_value("the enemy of a helicopter", input_packet.r_s16(), eEnemyEntity, eEnemyNone);
    input_packet.r_fvector3(destEnemyPos);
    destEnemyID = input_packet.r_u16();

    fire_trail_length_des = input_packet.r_float();
    bUseFireTrail = !!input_packet.r_u8();
}

void CHelicopter::SetFireTrailLength(float val) { m_enemy.fire_trail_length_des = val; }
bool CHelicopter::UseFireTrail() { return m_enemy.bUseFireTrail; }
void CHelicopter::UseFireTrail(bool val)
{
    m_enemy.bUseFireTrail = val;
    m_stats.dispersion = val ? m_trail_dispersion : m_gun_def->stats.dispersion;
}

void SHeliBodyState::Load(LPCSTR section)
{
    Nav::FlightModel& model = m_flight.body.model;
    model.rotor = true;
    model.bank_rate = pSettings->r_float(section, "model_angular_sp_bank");
    model.dip_rate = pSettings->r_float(section, "model_angular_sp_pitch");
    model.dip_by_speed = pSettings->r_float(section, "model_pitch_koef");
    model.bank_by_aim = pSettings->r_float(section, "model_bank_koef");
}

void SHeliBodyState::reinit(const Fmatrix& place)
{
    type = eBodyByPath;
    b_looking_at_point = false;
    looking_point.set(0.0f, 0.0f, 0.0f);
    Fvector& hpb = m_flight.body.state().hpb;
    place.getHPB(hpb.x, hpb.y, hpb.z);
}

void SHeliBodyState::LookAtPoint(Fvector point, bool do_it)
{
    b_looking_at_point = do_it;
    looking_point = point;
    type = (do_it) ? eBodyToPoint : eBodyByPath;
}

void SHeliBodyState::save(NET_Packet& output_packet)
{
    const Fvector& hpb = m_flight.body.now().hpb;
    output_packet.w_s16((s16)type);
    output_packet.w_u8(b_looking_at_point ? 1 : 0);
    output_packet.w_float(hpb.x);
    output_packet.w_float(hpb.y);
    output_packet.w_float(hpb.z);
}

void SHeliBodyState::load(IReader& input_packet)
{
    Fvector& hpb = m_flight.body.state().hpb;
    type = saved_value("the body of a helicopter", input_packet.r_s16(), eBodyToPoint, eBodyByPath);
    b_looking_at_point = !!input_packet.r_u8();
    hpb.x = input_packet.r_float();
    hpb.y = input_packet.r_float();
    hpb.z = input_packet.r_float();
}
