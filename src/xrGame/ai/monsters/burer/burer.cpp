#include "StdAfx.h"
#include "burer.h"
#include "xrPhysics/PhysicsShell.h"
#include "CharacterPhysicsSupport.h"
#include "Actor.h"
#include "burer_brain.h"
#include "Include/xrRender/KinematicsAnimated.h"
#include "sound_player.h"
#include "Level.h"
#include "ai_monster_space.h"
#include "level_debug.h"
#include "ai/monsters/monster_velocity_space.h"
#include "GamePersistent.h"
#include "ai/monsters/control_animation_base.h"
#include "ai/monsters/control_movement_base.h"
#include "burer_fast_gravi.h"
#include "ai/monsters/anti_aim_ability.h"
#include "Inventory.h"
#include "ActorCondition.h"
#include "xrEngine/xr_level_controller.h"
#include "Weapon.h"
#include "xrCore/_vector3d_ext.h"
#include "ai/monsters/control_direction_base.h"

bool CBurer::can_scan = true;

CBurer::CBurer()
{
    Brain.reset(xr_new<CBurerBrain>(this));

    m_fast_gravi = xr_new<CBurerFastGravi>();

    control().add(m_fast_gravi, ControlCom::eComCustom1);
}

CBurer::~CBurer()
{
    xr_delete(m_fast_gravi);
}

void CBurer::reinit()
{
    inherited::reinit();

    DeactivateShield();

    time_last_scan = 0;
}

void CBurer::net_Destroy() { inherited::net_Destroy(); }
void CBurer::reload(LPCSTR section)
{
    inherited::reload(section);

    // add specific sounds
    sound().add(pSettings->r_string(section, "sound_gravi_attack"), DEFAULT_SAMPLE_COUNT, SOUND_TYPE_MONSTER_ATTACKING,
        MonsterSound::eHighPriority + 2, u32(MonsterSound::eBaseChannel), eMonsterSoundGraviAttack, "head");

    sound().add(pSettings->r_string(section, "sound_tele_attack"), DEFAULT_SAMPLE_COUNT, SOUND_TYPE_MONSTER_ATTACKING,
        MonsterSound::eHighPriority + 3, u32(MonsterSound::eBaseChannel), eMonsterSoundTeleAttack, "head");
}

void CBurer::ActivateShield() { m_shield_active = true; }
void CBurer::DeactivateShield() { m_shield_active = false; }
void CBurer::Load(LPCSTR section)
{
    inherited::Load(section);

    particle_gravi_wave = pSettings->r_string(section, "Particle_Gravi_Wave");
    particle_gravi_prepare = pSettings->r_string(section, "Particle_Gravi_Prepare");
    particle_tele_object = pSettings->r_string(section, "Particle_Tele_Object");

    sound_gravi_wave.create(pSettings->r_string(section, "sound_gravi_wave"), st_Effect, SOUND_TYPE_WORLD);
    sound_tele_hold.create(pSettings->r_string(section, "sound_tele_hold"), st_Effect, SOUND_TYPE_WORLD);
    sound_tele_throw.create(pSettings->r_string(section, "sound_tele_throw"), st_Effect, SOUND_TYPE_WORLD);

    m_gravi.speed = pSettings->r_float(section, "Gravi_Speed");
    m_gravi.step = pSettings->r_float(section, "Gravi_Step");
    m_gravi.time_to_hold = pSettings->r_u32(section, "Gravi_Time_To_Hold");
    m_gravi.radius = pSettings->r_float(section, "Gravi_Radius");
    m_gravi.impulse_to_objects = pSettings->r_float(section, "Gravi_Impulse_To_Objects");
    m_gravi.impulse_to_enemy = pSettings->r_float(section, "Gravi_Impulse_To_Enemy");
    m_gravi.hit_power = pSettings->r_float(section, "Gravi_Hit_Power");

    m_gravi.min_dist = pSettings->read_if_exists<float>(section, "Gravi_MinDist", 1.0f);
    m_gravi.max_dist = pSettings->read_if_exists<float>(section, "Gravi_MaxDist", m_gravi.radius * 3.0f);

    const u32 default_cooldown = u32(std::round(m_gravi.impulse_to_enemy / m_gravi.hit_power * 5.0f));
    m_gravi.cooldown = pSettings->read_if_exists<u32>(section, "Gravi_Cooldown", default_cooldown);

    m_weight_to_stamina_hit = READ_IF_EXISTS(pSettings, r_float, section, "weight_to_stamina_hit", 0.02f);
    m_weapon_drop_stamina_k = READ_IF_EXISTS(pSettings, r_float, section, "weapon_drop_stamina_k", 3.f);

    m_runaway_distance = READ_IF_EXISTS(pSettings, r_float, section, "runaway_distance", 6.f);
    m_normal_distance = READ_IF_EXISTS(pSettings, r_float, section, "normal_distance", 12.f);
    m_max_runaway_time = READ_IF_EXISTS(pSettings, r_u32, section, "max_runaway_time", 5000);

    m_weapon_drop_velocity = READ_IF_EXISTS(pSettings, r_float, section, "weapon_drop_velocity", 8);

    m_shield_cooldown = READ_IF_EXISTS(pSettings, r_u32, section, "shield_cooldown", 4000);
    m_shield_time = READ_IF_EXISTS(pSettings, r_u32, section, "shield_time", 3000);
    m_shield_keep_particle = READ_IF_EXISTS(pSettings, r_string, section, "shield_keep_particle", 0);
    m_shield_keep_particle_period = READ_IF_EXISTS(pSettings, r_u32, section, "shield_keep_particle_period", 1000);

    m_tele_max_handled_objects = pSettings->r_u32(section, "Tele_Max_Handled_Objects");
    m_tele_max_time = READ_IF_EXISTS(pSettings, r_u32, section, "Tele_Max_Time", 10000);
    m_tele_time_to_hold = pSettings->r_u32(section, "Tele_Time_To_Hold");
    m_tele_object_min_mass = pSettings->r_float(section, "Tele_Object_Min_Mass");
    m_tele_object_max_mass = pSettings->r_float(section, "Tele_Object_Max_Mass");
    m_tele_find_radius = pSettings->r_float(section, "Tele_Find_Radius");
    m_tele_min_distance = READ_IF_EXISTS(pSettings, r_float, section, "tele_min_distance", 8);
    m_tele_max_distance = READ_IF_EXISTS(pSettings, r_float, section, "tele_max_distance", 30);
    m_tele_raise_speed = READ_IF_EXISTS(pSettings, r_float, section, "tele_raise_speed", 5.f);
    m_tele_fly_velocity = READ_IF_EXISTS(pSettings, r_float, section, "tele_fly_velocity", 30.f);
    m_tele_object_height = READ_IF_EXISTS(pSettings, r_float, section, "tele_object_height", 2.f);

    particle_fire_shield = pSettings->r_string(section, "Particle_Shield");

    // Who has no motion for the wave itself strikes with the three of getting ready for it.
    m_use_three_gravi_anims = !xr_strcmp(anim().prefix(eAnimGraviFire), "stand_gravi_");

    m_force_gravi_attack = false;

    PostLoad(section);
}

void CBurer::PostLoad(LPCSTR section)
{
    inherited::PostLoad(section);
    m_anti_aim->set_callback(MakeDelegate<&CBurer::StaminaHit>(this));
}

void CBurer::shedule_Update(u32 dt)
{
    inherited::shedule_Update(dt);

    CTelekinesis::schedule_update();
}

void CBurer::CheckSpecParams(u32 spec_params) {}
void CBurer::StaminaHit()
{
    if (GodMode())
    {
        return;
    }

    CWeapon* const active_weapon = smart_cast<CWeapon*>(Actor()->inventory().ActiveItem());
    if (!active_weapon)
    {
        return;
    }

    float const weight = active_weapon->Weight();
    float const stamina_hit = weight * m_weight_to_stamina_hit;

    bool const do_weapon_drop = Actor()->conditions().GetPower() < stamina_hit * m_weapon_drop_stamina_k;

    Actor()->conditions().PowerHit(stamina_hit, false);

    if (do_weapon_drop)
    {
        Fvector dir = Actor()->Direction();
        if (dir.y < 0.f)
        {
            dir.y = -dir.y;
        }
        active_weapon->SetActivationSpeedOverride(normalize(dir) * m_weapon_drop_velocity);

        if (!Actor()->inventory().Action((u16)kDROP, CMD_STOP))
        {
            Actor()->g_PerformDrop();
        }
    }
}

void CBurer::UpdateGraviObject()
{
    if (!m_gravi_object.active)
    {
        return;
    }

    if (!m_gravi_object.enemy || (m_gravi_object.enemy && m_gravi_object.enemy->getDestroy()))
    {
        m_gravi_object.deactivate();
        return;
    }

    if (m_gravi_object.from_pos.distance_to(m_gravi_object.cur_pos) >
        m_gravi_object.from_pos.distance_to(m_gravi_object.target_pos))
    {
        m_gravi_object.deactivate();
        return;
    }

    float dt = float(Device.dwTimeGlobal - m_gravi_object.time_last_update);
    float dist = dt * float(m_gravi.speed) / 1000.f;

    if (dist < m_gravi.step)
        return;

    Fvector new_pos;
    Fvector dir;
    dir.sub(m_gravi_object.target_pos, m_gravi_object.cur_pos);
    dir.normalize();

    new_pos.mad(m_gravi_object.cur_pos, dir, dist);

    // Trace to enemy
    Fvector enemy_center;
    m_gravi_object.enemy->Center(enemy_center);
    dir.sub(enemy_center, new_pos);
    dir.normalize();

    float trace_dist = float(m_gravi.step);

    collide::rq_result l_rq;
    if (Level().ObjectSpace.RayPick(new_pos, dir, trace_dist, collide::rqtBoth, l_rq, nullptr))
    {
        const IGameObject* enemy = smart_cast<const IGameObject*>(m_gravi_object.enemy);
        if ((l_rq.O == enemy) && (l_rq.range < trace_dist))
        {
            // check for visibility
            if (eye().sees(enemy))
            {
                Fvector impulse_dir;

                impulse_dir.set(0.0f, 0.0f, 1.0f);
                impulse_dir.normalize();

                HitEntity(m_gravi_object.enemy, m_gravi.hit_power, m_gravi.impulse_to_enemy, impulse_dir,
                    ALife::eHitTypeExplosion, false);
                m_gravi_object.deactivate();
                return;
            }
        }
    }

    m_gravi_object.cur_pos = new_pos;
    m_gravi_object.time_last_update = Device.dwTimeGlobal;

    // ---------------------------------------------------------------------
    // draw particle
    CParticlesObject* ps = CParticlesObject::Create(particle_gravi_wave, TRUE);

    // вычислить позицию и направленность партикла
    Fmatrix pos;
    pos.identity();
    pos.k.set(dir);
    Fvector::generate_orthonormal_basis_normalized(pos.k, pos.j, pos.i);
    // установить позицию
    pos.translate_over(m_gravi_object.cur_pos);

    ps->UpdateParent(pos, zero_vel);
    ps->Play(false);

    // hit objects
    m_nearest.clear();
    Level().ObjectSpace.GetNearest(m_nearest, m_gravi_object.cur_pos, m_gravi.radius, nullptr);

    for (u32 i = 0; i < m_nearest.size(); i++)
    {
        CPhysicsShellHolder* obj = smart_cast<CPhysicsShellHolder*>(m_nearest[i]);
        if (!obj || !obj->m_pPhysicsShell || is_quest_item(obj))
            continue;

        Fvector dir;
        dir.sub(obj->Position(), m_gravi_object.cur_pos);
        dir.normalize();
        obj->m_pPhysicsShell->applyImpulse(dir, m_gravi.impulse_to_objects * obj->m_pPhysicsShell->getMass());
    }

    // играть звук
    Fvector snd_pos = m_gravi_object.cur_pos;
    snd_pos.y += 0.5f;
    if (sound_gravi_wave._feedback())
    {
        sound_gravi_wave.set_position(snd_pos);
    }
    else
        sound_gravi_wave.play_at_pos(nullptr, snd_pos);
}

void CBurer::UpdateCL()
{
    inherited::UpdateCL();

    UpdateGraviObject();
}

void CBurer::StartGraviPrepare()
{
    const CEntityAlive* enemy = EnemyMan.get_enemy();
    if (!enemy)
        return;

    CActor* pA = const_cast<CActor*>(smart_cast<const CActor*>(enemy));
    if (!pA)
        return;

    pA->CParticlesPlayer::StartParticles(particle_gravi_prepare, Fvector().set(0.0f, 0.1f, 0.0f), pA->ID());
}
void CBurer::StopGraviPrepare()
{
    CActor* pA = Actor();
    if (!pA)
        return;
    pA->CParticlesPlayer::StopParticles(particle_gravi_prepare, BI_NONE, true);
}

void CBurer::StartTeleObjectParticle(CGameObject* pO)
{
    CParticlesPlayer* PP = smart_cast<CParticlesPlayer*>(pO);
    if (!PP)
        return;
    PP->StartParticles(particle_tele_object, Fvector().set(0.0f, 0.1f, 0.0f), pO->ID());
}
void CBurer::StopTeleObjectParticle(CGameObject* pO)
{
    CParticlesPlayer* PP = smart_cast<CParticlesPlayer*>(pO);
    if (!PP)
        return;
    PP->StopParticles(particle_tele_object, BI_NONE, true);
}

void CBurer::Hit(SHit* pHDS)
{
    if (m_shield_active && pHDS->hit_type == ALife::eHitTypeFireWound && Device.dwFrame != last_hit_frame)
    {
        // вычислить позицию и направленность партикла
        Fmatrix pos;
        CParticlesPlayer::MakeXFORM(this, pHDS->bone(), pHDS->dir, pHDS->p_in_bone_space, pos);

        // установить particles
        CParticlesObject* ps = CParticlesObject::Create(particle_fire_shield, TRUE);

        ps->UpdateParent(pos, Fvector().set(0.f, 0.f, 0.f));
        GamePersistent().ps_schedule_play(ps);
    }
    else if (!m_shield_active)
    {
        inherited::Hit(pHDS);
    }

    last_hit_frame = Device.dwFrame;
}

void CBurer::Die(IGameObject* who)
{
    inherited::Die(who);

    if (com_man().ta_is_active())
    {
        com_man().ta_deactivate();
    }

    CTelekinesis::Deactivate();
}

void CBurer::net_Relcase(IGameObject* O)
{
    inherited::net_Relcase(O);

    if (m_gravi_object.enemy == O)
        m_gravi_object.deactivate();
}

#ifdef DEBUG
CBaseMonster::SDebugInfo CBurer::show_debug_info()
{
    CBaseMonster::SDebugInfo info = inherited::show_debug_info();
    if (!info.active)
        return CBaseMonster::SDebugInfo();

    string128 text;
    DBG().text(this).add_item(text, info.x, info.y += info.delta_y, info.color);
    DBG().text(this).add_item(
        "---------------------------------------", info.x, info.y += info.delta_y, info.delimiter_color);

    return CBaseMonster::SDebugInfo();
}
#endif

void CBurer::face_enemy()
{
    if (!EnemyMan.get_enemy())
    {
        return;
    }
    Fvector const enemy_pos = EnemyMan.known_position();
    Fvector const self_pos = Position();
    Fvector const self2enemy = enemy_pos - self_pos;
    bool const good_aiming = angle_between_vectors(self2enemy, Direction()) < deg2rad(20.f);

    if (!good_aiming)
    {
        dir().face_target(enemy_pos);
    }

    set_action(ACT_STAND_IDLE);
}

bool CBurer::CanDeactivateShieldEarly() const
{
    CEntityAlive const* enemy = EnemyMan.get_enemy();
    if (!enemy)
        return true;

    auto* inv_owner = smart_cast<const CInventoryOwner*>(enemy);
    if (!inv_owner)
        return false;

    CWeapon* const active_weapon = smart_cast<CWeapon*>(inv_owner->inventory().ActiveItem());

    // When there's no weapon we should return false, otherwise
    // it would be easy to exploit the shield:
    // i.e. hide the weapon, see shield deactivated, take the weapon again.
    if (active_weapon && active_weapon->GetState() == CWeapon::eReload)
    {
        // We want burers to be smart enough, so return true only
        // if the enemy has a weapon right now and reloading it.
        return true;
    }

    return false;
}
