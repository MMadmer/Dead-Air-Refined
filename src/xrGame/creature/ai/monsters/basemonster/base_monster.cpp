#include "StdAfx.h"
#include "creature/ai/monsters/basemonster/base_monster.h"
#include "xrPhysics/PhysicsShell.h"
#include "base/Hit.h"
#include "object/PHDestroyable.h"
#include "object/CharacterPhysicsSupport.h"
#include "xrAICore/Navigation/game_level_cross_table.h"
#include "xrAICore/Navigation/game_graph.h"
#include "xrAICore/Navigation/level_graph.h"
#include "object/PHMovementControl.h"
#include "creature/ai/monsters/ai_monster_squad_manager.h"
#include "creature/cover_evaluators.h"
#include "creature/before_hit.h"
#include "Include/xrRender/KinematicsAnimated.h"
#include "creature/memory_manager.h"
#include "object/visual_memory_manager.h"
#include "base/ai/monsters/monster_velocity_space.h"
#include "creature/sound_player.h"
#include "object/Level.h"
#include "creature/ai/monsters/monster_brain.h"
#include "creature/ai/monsters/controlled_entity.h"
#include "creature/ai/monsters/creature_kind.h"
#include "creature/ai/monsters/control_animation_base.h"
#include "creature/ai/monsters/control_direction_base.h"
#include "creature/ai/monsters/control_movement_base.h"
#include "creature/ai/monsters/control_path_builder_base.h"
#include "creature/ai/monsters/anomaly_detector.h"
#include "creature/ai/monsters/monster_cover_manager.h"
#include "creature/ai/monsters/monster_home.h"
#include "item/Inventory.h"
#include "creature/ai/monsters/ai_monster_squad.h"
#include "player/Actor.h"
#include "xrAICore/Navigation/ai_object_location.h"
#include "xrAICore/Navigation/ai_object_location_impl.h"
#include "base/ai_space.h"
#include "xrScriptEngine/script_engine.hpp"
#include "xrCore/Animation/Bone.hpp"
#include "creature/ai/monsters/anti_aim_ability.h"

// Lain: added
#include "Common/LevelStructure.hpp"
#include "creature/ai/monsters/ai_monster_shared_data.h"
#include "creature/ai/monsters/control_animation.h"
#include "creature/ai/monsters/control_manager.h"
#include "creature/ai/monsters/control_path_builder.h"
#include "creature/ai/monsters/creature_part.h"
#include "creature/ai/monsters/creature_traits.h"
#include "creature/ai/monsters/monster_sound_defs.h"
#include "creature/ai/monsters/state.h"
#include "alife/ai_trace.h"
#include "base/combat/Damage.h"
#include "Common/world/BodyFrame.h"
#include "object/creature_drive.h"
#include "object/Entity.h"
#include "base/game_event.h"
#include "object/GameObject.h"
#include "item/inventory_item.h"
#include "creature/movement_manager.h"
#include "object/ParticlesObject.h"
#include "level/restricted_object.h"
#include "object/seats/SeatOccupant.h"
#include "object/ShootingObject.h"
#include "creature/steering_behaviour.h"
#include "xrEngine/Feel_Touch.h"
#include "xrEngine/IGame_Level.h"
#include "xrEngine/xr_object_list.h"
#include "base/inventory_space.h"
#include "base/xrMessages.h"
#include "item/item_manager.h"
#include "xrCore/Tuning.h"

namespace
{
// configs\engine\beast_senses.ltx
struct Remembers // ms
{
    u32 sounds, corpses, hits;

    void Read(const Tuning::Section& in)
    {
        in(sounds, "sounds");
        in(corpses, "corpses");
        in(hits, "hits");
    }
};
const Tuning::Table<Remembers> g_remembers{"engine_beast_memory"};

struct Reached
{
    float aside, height, far_aside, spare;
    u32 given_up, reached_again, left_home; // ms

    void Read(const Tuning::Section& in)
    {
        in(aside, "aside");
        in(height, "height");
        in(far_aside, "far_aside");
        in(spare, "spare");
        in(given_up, "given_up");
        in(reached_again, "reached_again");
        in(left_home, "left_home");
    }
};
const Tuning::Table<Reached> g_reached{"engine_beast_reached"};

struct BodyHeeds
{
    float push_longest, push_fastest;
    u32 bumps_lightly; // ms
    float voices_within;
    u32 dropped; // ms
    float eyes_shown;

    void Read(const Tuning::Section& in)
    {
        in(push_longest, "push_longest");
        in(push_fastest, "push_fastest");
        in(bumps_lightly, "bumps_lightly");
        in(voices_within, "voices_within");
        in(dropped, "dropped");
        in(eyes_shown, "eyes_shown");
    }
};
const Tuning::Table<BodyHeeds> g_body_heeds{"engine_beast_body_heeds"};
} // namespace

CBaseMonster::CBaseMonster(pcstr species)
    : m_species(species), m_psy_aura(this, "psy"), m_radiation_aura(this, "radiation"), m_fire_aura(this, "fire"),
      m_base_aura(this, "base")
{
    m_pPhysics_support = xr_new<CCharacterPhysicsSupport>(CCharacterPhysicsSupport::etBitting, this);

    // Components external init

    m_control_manager = xr_new<CControl_Manager>(this);

    SoundMemory.init_external(this, g_remembers->sounds);
    CorpseMemory.init_external(this, g_remembers->corpses);
    HitMemory.init_external(this, g_remembers->hits);

    EnemyMan.init_external(this);
    CorpseMan.init_external(this);

    // Инициализация параметров анимации

    MeleeChecker.init_external(this);
    Morale.init_external(this);

    control().add(&m_com_manager, ControlCom::eControlCustom);

    m_com_manager.add_ability(ControlCom::eControlSequencer);
    m_com_manager.add_ability(ControlCom::eControlTripleAnimation);

    m_anomaly_detector = xr_new<CAnomalyDetector>(this);
    CoverMan = xr_new<CMonsterCoverManager>(this);

    Home = xr_new<CMonsterHome>(this);

    com_man().add_ability(ControlCom::eComCriticalWound);

    m_steer_manager = nullptr;
    m_grouping_behaviour = nullptr;

    m_last_grouping_behaviour_update_tick = 0;
    m_feel_enemy_who_just_hit_max_distance = 0;
    m_feel_enemy_max_distance = 0;

    m_anti_aim = nullptr;
    m_head_bone_name = usual_head_bone();

    m_first_tick_enemy_inaccessible = 0;
    m_last_tick_enemy_inaccessible = 0;
    m_first_tick_object_not_at_home = 0;
}

CBaseMonster::~CBaseMonster()
{
    xr_delete(m_anti_aim);
    xr_delete(m_steer_manager);
    xr_delete(m_pPhysics_support);
    xr_delete(m_enemy_cover_evaluator);
    xr_delete(m_cover_evaluator_close_point);

    xr_delete(m_control_manager);

    xr_delete(m_anim_base);
    xr_delete(m_move_base);
    xr_delete(m_path_base);
    xr_delete(m_dir_base);

    xr_delete(m_anomaly_detector);
    xr_delete(CoverMan);
    xr_delete(Home);
}

void CBaseMonster::update_pos_by_grouping_behaviour()
{
    if (!m_grouping_behaviour)
    {
        return;
    }

    const Fvector acc = drive().frame().flat(get_steer_manager()->calc_acceleration());

    if (!m_last_grouping_behaviour_update_tick)
    {
        m_last_grouping_behaviour_update_tick = Device.dwTimeGlobal;
    }

    const float dt =
        std::min(0.001f * (Device.dwTimeGlobal - m_last_grouping_behaviour_update_tick), g_body_heeds->push_longest);

    m_last_grouping_behaviour_update_tick = Device.dwTimeGlobal;

    const Fvector old_pos = Position();
    Fvector offs = acc * dt;
    const float offs_mag = magnitude(offs);

    if (offs_mag < 0.000001f)
    {
        // too little force applied, ignore it and save cpu
        return;
    }

    const float max_offs = g_body_heeds->push_fastest * dt;
    if (offs_mag > max_offs)
        offs.set_length(max_offs);

    Fvector new_pos = old_pos + offs;

    const u32 old_vertex = ai_location().level_vertex_id();
    u32 new_vertex = ai().level_graph().check_position_in_direction(old_vertex, old_pos, new_pos);

    if (!ai().level_graph().valid_vertex_id(new_vertex))
    {
        // aiming out of ai-map, ignore
        return;
    }

    // use physics simulation to slide along obstacles
    character_physics_support()->movement()->VirtualMoveTo(new_pos, new_pos);

    if (!ai().level_graph().valid_vertex_position(new_pos))
    {
        // aiming out of ai-map, ignore
        return;
    }

    new_vertex = ai().level_graph().check_position_in_direction(old_vertex, old_pos, new_pos);

    if (!ai().level_graph().valid_vertex_id(new_vertex))
    {
        return;
    }

    // finally, new position is valid on the ai-map, we can use it
    character_physics_support()->movement()->SetPosition(new_pos);
    Position() = new_pos;
    ai_location().level_vertex(new_vertex);
}

bool accessible_epsilon(CBaseMonster* const object, Fvector const pos, float epsilon)
{
    Fvector const offsets[] = {Fvector().set(0.f, 0.f, 0.f), Fvector().set(-epsilon, 0.f, 0.f),
        Fvector().set(+epsilon, 0.f, 0.f), Fvector().set(0.f, 0.f, -epsilon), Fvector().set(0.f, 0.f, +epsilon)};

    for (u32 i = 0; i < sizeof(offsets) / sizeof(offsets[0]); ++i)
    {
        if (object->movement().restrictions().accessible(pos + offsets[i]))
            return true;
    }

    return false;
}

static bool enemy_inaccessible(CBaseMonster* const object)
{
    if (!object->EnemyMan.get_enemy())
        return false;

    u32 const enemy_vertex = object->EnemyMan.known_vertex();
    if (!ai().level_graph().valid_vertex_id(enemy_vertex))
        return true;

    Fvector const enemy_pos = object->EnemyMan.known_position();
    if (object->drive().finds_own_way())
    {
        if (object->drive().leads_nowhere(enemy_vertex))
            return true;
    }
    else
    {
        Fvector const enemy_vert_pos = ai().level_graph().vertex_position(enemy_vertex);

        float const xz_dist_to_vertex = enemy_vert_pos.distance_to_xz(enemy_pos);
        float const y_dist_to_vertex = _abs(enemy_vert_pos.y - enemy_pos.y);

        if (xz_dist_to_vertex > g_reached->aside && y_dist_to_vertex > g_reached->height)
            return true;

        if (xz_dist_to_vertex > g_reached->far_aside)
            return true;
    }

    if (!object->Home->at_home(enemy_pos))
        return true;

    if (!accessible_epsilon(object, enemy_pos, g_reached->spare))
        return true;

    if (!ai().level_graph().valid_vertex_position(enemy_pos))
        return true;

    return false;
}

bool CBaseMonster::knows_place_of(const CEntityAlive& creature) const
{
    return m_omniscient || memory().visual().visible_right_now(&creature);
}

bool CBaseMonster::enemy_accessible()
{
    if (!m_first_tick_enemy_inaccessible)
        return true;

    if (EnemyMan.get_enemy())
    {
        u32 const enemy_vertex = EnemyMan.known_vertex();
        if (ai_location().level_vertex_id() == enemy_vertex)
            return false;
    }

    if (Device.dwTimeGlobal < m_first_tick_enemy_inaccessible + g_reached->given_up)
        return true;

    return false;
}

bool CBaseMonster::at_home()
{
    return !m_first_tick_object_not_at_home ||
        (Device.dwTimeGlobal < m_first_tick_object_not_at_home + g_reached->left_home);
}

void CBaseMonster::update_enemy_accessible_and_at_home_info()
{
    if (!Home->at_home())
    {
        if (!m_first_tick_object_not_at_home)
            m_first_tick_object_not_at_home = Device.dwTimeGlobal;
    }
    else
        m_first_tick_object_not_at_home = 0;

    if (!EnemyMan.get_enemy())
    {
        m_first_tick_enemy_inaccessible = 0;
        m_last_tick_enemy_inaccessible = 0;
        return;
    }

    if (::enemy_inaccessible(this))
    {
        if (!m_first_tick_enemy_inaccessible)
            m_first_tick_enemy_inaccessible = Device.dwTimeGlobal;

        m_last_tick_enemy_inaccessible = Device.dwTimeGlobal;
    }
    else
    {
        if (m_last_tick_enemy_inaccessible &&
            Device.dwTimeGlobal - m_last_tick_enemy_inaccessible > g_reached->reached_again)
        {
            m_first_tick_enemy_inaccessible = 0;
            m_last_tick_enemy_inaccessible = 0;
        }
    }
}

void CBaseMonster::UpdateCL()
{
    const AiTrace::Update update(ID(), AiTrace::Work::Frame);
    for (const auto& part : m_parts)
        part->begin_frame();

    if (EatedCorpse && !CorpseMemory.is_valid_corpse(EatedCorpse))
    {
        EatedCorpse = nullptr;
    }

    if (g_Alive() && !sitting())
        control().animation().judge_strikes();
    else
        control().animation().drop_strikes();

    inherited::UpdateCL();

    if (g_Alive() && !sitting())
    {
        CStepManager::update(false);

        update_pos_by_grouping_behaviour();
    }

    if (!sitting())
        control().update_frame();

    m_pPhysics_support->in_UpdateCL();

    for (const auto& part : m_parts)
        part->update_frame();

    m_dangling.update(*this);
}

void CBaseMonster::shedule_Update(u32 dt)
{
    const AiTrace::Update update(ID(), AiTrace::Work::Schedule);
    inherited::shedule_Update(dt);

    update_eyes_visibility();

    if (m_anti_aim)
    {
        m_anti_aim->update_schedule();
    }

    m_psy_aura.update_schedule();
    m_fire_aura.update_schedule();
    m_base_aura.update_schedule();
    m_radiation_aura.update_schedule();

    if (!sitting())
        control().update_schedule();

    Morale.update_schedule(dt);

    m_anomaly_detector->update_schedule();

    m_pPhysics_support->in_shedule_Update(dt);

    for (const auto& part : m_parts)
        part->update();
}

void CBaseMonster::got_up(Seat& seat, const Fvector& feet, const Fvector& velocity)
{
    inherited::got_up(seat, feet, velocity);
    // The motion it had before it sat down plays again.
    control().animation().restart(0.f);
}

// The legs, the steps, the springs of a blow and the body of the physics are those of one model. The motion goes on where it
// was; who sits has the one of the seat, and its own begins anew as it gets up.
void CBaseMonster::OnChangeVisual()
{
    inherited::OnChangeVisual();
    if (!getReady() || !Visual())
        return;
    m_pPhysics_support->in_ChangeVisual();
    CStepManager::reload(cNameSect().c_str());
    if (sitting())
        return;
    CControlAnimation& animation = control().animation();
    animation.restart(animation.moment());
}

//////////////////////////////////////////////////////////////////////
// Other functions
//////////////////////////////////////////////////////////////////////

void CBaseMonster::Die(IGameObject* who)
{
    for (const auto& part : m_parts)
        part->begin_death();

    if (Brain)
        Brain->critical_finalize();

    m_psy_aura.on_monster_death();
    m_radiation_aura.on_monster_death();
    m_fire_aura.on_monster_death();
    m_base_aura.on_monster_death();

    if (m_anti_aim)
    {
        m_anti_aim->on_monster_death();
    }

    inherited::Die(who);

    if (is_special_killer(who))
        sound().play(MonsterSound::eMonsterSoundDieInAnomaly);
    else
        sound().play(MonsterSound::eMonsterSoundDie);

    monster_squad().remove_member(this);

    if (m_controlled)
        m_controlled->on_die();

    for (const auto& part : m_parts)
        part->on_death();
}

void CBaseMonster::Hit(SHit* pHDS)
{
    if (!BeforeHit::mutant_takes(*this, *pHDS))
        return;

    for (const auto& part : m_parts)
        part->begin_hit(*pHDS);

    if (!std::ranges::all_of(m_parts, [pHDS](const auto& part) { return part->takes(*pHDS); }))
        return;

    take_hit(pHDS);
    for (const auto& part : m_parts)
        part->on_hit(*pHDS);
}

void CBaseMonster::set_ignore_collision_hit(const bool value)
{
    // It lands at the feet of the one it has missed and slides into him.
    if (ignore_collision_hit && !value)
        bump_lightly();
    ignore_collision_hit = value;
}

void CBaseMonster::bump_lightly()
{
    m_bumps_lightly_until = Device.dwTimeGlobal + g_body_heeds->bumps_lightly;
}

bool CBaseMonster::ObjectBumpsLightly() const
{
    return g_Alive() && (ignore_collision_hit || Device.dwTimeGlobal < m_bumps_lightly_until);
}

void CBaseMonster::take_hit(SHit* pHDS)
{
    if (ignore_collision_hit && (pHDS->hit_type == ALife::eHitTypeStrike))
        return;

    if (invulnerable())
        return;

    if (g_Alive())
        if (!critically_wounded())
            update_critical_wounded(pHDS->boneID, pHDS->power);

    // A monster without a protections section has a hide too, one of no armour that nothing pierces: a bullet does the least
    // share of its power to it.
    combat::Load load{pHDS->power, pHDS->armor_piercing, pHDS->hit_type, pHDS->boneID};
    combat::through_hide(load, m_fSkinArmor, m_fHitFracMonster);
    pHDS->power = load.power;

    inherited::Hit(pHDS);
}

void CBaseMonster::PHHit(SHit& H) { m_pPhysics_support->in_Hit(H); }
CPHDestroyable* CBaseMonster::ph_destroyable() { return smart_cast<CPHDestroyable*>(character_physics_support()); }
bool CBaseMonster::useful(const CItemManager* manager, const CGameObject* object) const
{
    const Fvector& object_pos = object->Position();
    if (!movement().restrictions().accessible(object_pos))
    {
        return false;
    }

    // Lain: added (temp?) guard due to bug http://tiger/bugz/view.php?id=15983
    // sometimes accessible(object->Position())) returns true
    // but accessible(ai_location().level_vertex_id()) crashes
    // because level_vertex_id is not valid, so this code syncs vertex_id with position
    if (!ai().level_graph().valid_vertex_id(object->ai_location().level_vertex_id()))
    {
        u32 vertex_id = ai().level_graph().vertex_id(object_pos);
        if (!ai().level_graph().valid_vertex_id(vertex_id))
        {
            return false;
        }
        object->ai_location().level_vertex(vertex_id);
    }

    if (!movement().restrictions().accessible(object->ai_location().level_vertex_id()))
    {
        return false;
    }

    const CEntityAlive* pCorpse = smart_cast<const CEntityAlive*>(object);
    if (!pCorpse)
    {
        return false;
    }

    if (!pCorpse->g_Alive())
    {
        return true;
    }

    return false;
}

float CBaseMonster::evaluate(const CItemManager* manager, const CGameObject* object) const { return (0.f); }
//////////////////////////////////////////////////////////////////////////

void CBaseMonster::ChangeTeam(int team, int squad, int group)
{
    if ((team == g_Team()) && (squad == g_Squad()) && (group == g_Group()))
        return;

    // remove from current team
    monster_squad().remove_member(this);
    inherited::ChangeTeam(team, squad, group);
    monster_squad().register_member(this);

    if (m_grouping_behaviour)
        m_grouping_behaviour->keep_clear();
}

void CBaseMonster::SetTurnAnimation(bool turn_left)
{
    (turn_left) ? anim().SetCurAnim(eAnimStandTurnLeft) : anim().SetCurAnim(eAnimStandTurnRight);
}

void CBaseMonster::set_state_sound(u32 type, bool once)
{
    if (once)
    {
        sound().play(type);
    }
    else
    {
        // handle situation, when monster want to play attack sound for the first time
        if ((type == MonsterSound::eMonsterSoundAggressive) &&
            (m_prev_sound_type != MonsterSound::eMonsterSoundAggressive))
        {
            sound().play(MonsterSound::eMonsterSoundAttackHit);
        }
        else
        {
            // get count of monsters in squad
            u8 objects_count = monster_squad().get_squad(this)->get_count(this, g_body_heeds->voices_within);

            // include myself
            objects_count++;
            VERIFY(objects_count > 0);

            u32 delay = 0;
            switch (type)
            {
            case MonsterSound::eMonsterSoundIdle:
                // check distance to actor

                if (Actor()->Position().distance_to(Position()) > db().m_fDistantIdleSndRange)
                {
                    delay = u32(float(db().m_dwDistantIdleSndDelay) * _sqrt(float(objects_count)));
                    type = MonsterSound::eMonsterSoundIdleDistant;
                }
                else
                {
                    delay = u32(float(db().m_dwIdleSndDelay) * _sqrt(float(objects_count)));
                }

                break;
            case MonsterSound::eMonsterSoundEat:
                delay = u32(float(db().m_dwEatSndDelay) * _sqrt(float(objects_count)));
                break;
            case MonsterSound::eMonsterSoundAggressive:
            case MonsterSound::eMonsterSoundPanic:
                delay = u32(float(db().m_dwAttackSndDelay) * _sqrt(float(objects_count)));
                break;
            }

            sound().play(type, 0, 0, delay);
        }
    }

    m_prev_sound_type = type;
}

bool CBaseMonster::feel_touch_on_contact(IGameObject* O) { return (inherited::feel_touch_on_contact(O)); }
bool CBaseMonster::feel_touch_contact(IGameObject* O)
{
    m_anomaly_detector->on_contact(O);
    return inherited::feel_touch_contact(O);
}

void CBaseMonster::TranslateActionToPathParams()
{
    bool bEnablePath = true;
    u32 vel_mask = 0;
    u32 des_mask = 0;

    EAction action = anim().m_tAction;
    if (action == ACT_RUN && kind().traits.walks_only)
        action = ACT_WALK_FWD;
    switch (action)
    {
    case ACT_STAND_IDLE:
    case ACT_SIT_IDLE:
    case ACT_LIE_IDLE:
    case ACT_EAT:
    case ACT_SLEEP:
    case ACT_REST:
    // jump
    // case ACT_JUMP:
    case ACT_LOOK_AROUND: bEnablePath = false; break;
    case ACT_ATTACK:
        if (!m_attack_on_move_params.enabled)
        {
            bEnablePath = false;
        }
        else
        {
            if (m_bDamaged)
            {
                vel_mask = MonsterMovement::eVelocityParamsRunDamaged;
                des_mask = MonsterMovement::eVelocityParameterRunDamaged;
            }
            else
            {
                vel_mask = MonsterMovement::eVelocityParamsRun;
                des_mask = MonsterMovement::eVelocityParameterRunNormal;
            }
        }
        break;

    case ACT_HOME_WALK_GROWL:
        vel_mask = MonsterMovement::eVelocityParamsWalkGrowl;
        des_mask = MonsterMovement::eVelocityParameterWalkGrowl;
        break;

    case ACT_HOME_WALK_SMELLING:
        vel_mask = MonsterMovement::eVelocityParamsWalkSmelling;
        des_mask = MonsterMovement::eVelocityParameterWalkSmelling;
        break;
    case ACT_WALK_FWD:
        if (m_bDamaged)
        {
            vel_mask = MonsterMovement::eVelocityParamsWalkDamaged;
            des_mask = MonsterMovement::eVelocityParameterWalkDamaged;
        }
        else
        {
            vel_mask = MonsterMovement::eVelocityParamsWalk;
            des_mask = MonsterMovement::eVelocityParameterWalkNormal;
        }
        break;
    case ACT_WALK_BKWD: break;
    case ACT_RUN:
        if (m_bDamaged)
        {
            vel_mask = MonsterMovement::eVelocityParamsRunDamaged;
            des_mask = MonsterMovement::eVelocityParameterRunDamaged;
        }
        else
        {
            vel_mask = MonsterMovement::eVelocityParamsRun;
            des_mask = MonsterMovement::eVelocityParameterRunNormal;
        }
        break;
    case ACT_DRAG:
        vel_mask = MonsterMovement::eVelocityParamsDrag;
        des_mask = MonsterMovement::eVelocityParameterDrag;

        anim().SetSpecParams(ASP_MOVE_BKWD);

        break;
    case ACT_STEAL:
        vel_mask = MonsterMovement::eVelocityParamsSteal;
        des_mask = MonsterMovement::eVelocityParameterSteal;
        break;
    default: break;
    }

    if (state_invisible)
    {
        vel_mask = MonsterMovement::eVelocityParamsInvisible;
        des_mask = MonsterMovement::eVelocityParameterInvisible;
    }

    if (m_force_real_speed)
        vel_mask = des_mask;

    if (bEnablePath)
    {
        path().set_velocity_mask(vel_mask);
        path().set_desirable_mask(des_mask);
        path().enable_path();
    }
    else
    {
        path().disable_path();
    }
}

void CBaseMonster::on_kill_enemy(const CEntity* obj)
{
    const CEntityAlive* entity = smart_cast<const CEntityAlive*>(obj);

    // добавить в список трупов
    CorpseMemory.add_corpse(entity);

    // удалить всю информацию о хитах
    HitMemory.remove_hit_info(entity);

    // удалить всю информацию о звуках
    SoundMemory.clear();
}

CMovementManager* CBaseMonster::create_movement_manager()
{
    m_movement_manager = xr_new<CControlPathBuilder>(this);

    control().add(m_movement_manager, ControlCom::eControlPath);
    control().install_path_manager(m_movement_manager);
    control().set_base_controller(m_path_base, ControlCom::eControlPath);

    return (m_movement_manager);
}

IFactoryObject* CBaseMonster::_construct()
{
    create_base_controls();

    control().add(m_anim_base, ControlCom::eControlAnimationBase);
    control().add(m_move_base, ControlCom::eControlMovementBase);
    control().add(m_path_base, ControlCom::eControlPathBase);
    control().add(m_dir_base, ControlCom::eControlDirBase);

    control().set_base_controller(m_anim_base, ControlCom::eControlAnimation);
    control().set_base_controller(m_move_base, ControlCom::eControlMovement);
    control().set_base_controller(m_dir_base, ControlCom::eControlDir);

    inherited::_construct();
    CStepManager::_construct();
    CInventoryOwner::_construct();
    return (this);
}

void CBaseMonster::create_base_controls()
{
    m_anim_base = xr_new<CControlAnimationBase>();
    m_move_base = xr_new<CControlMovementBase>();
    m_path_base = xr_new<CControlPathBuilderBase>();
    m_dir_base = xr_new<CControlDirectionBase>();
}

void CBaseMonster::set_action(EAction action) { anim().m_tAction = action; }
CParticlesObject* CBaseMonster::PlayParticles(
    const shared_str& name, const Fvector& position, const Fvector& dir, BOOL auto_remove, BOOL xformed)
{
    CParticlesObject* ps = CParticlesObject::Create(name.c_str(), auto_remove);

    // вычислить позицию и направленность партикла
    Fmatrix matrix;

    matrix.identity();
    matrix.k.set(dir);
    Fvector::generate_orthonormal_basis_normalized(matrix.k, matrix.j, matrix.i);
    matrix.translate_over(position);

    (xformed) ? ps->SetXFORM(matrix) : ps->UpdateParent(matrix, zero_vel);
    ps->Play(false);

    return ps;
}

void CBaseMonster::on_restrictions_change()
{
    inherited::on_restrictions_change();

    if (Brain)
        Brain->reinit();
}

void CBaseMonster::load_effector(LPCSTR section, LPCSTR line, SAttackEffector& effector)
{
    LPCSTR ppi_section = pSettings->r_string(section, line);
    effector.ppi = read_picture(ppi_section);
    effector.time = pSettings->r_float(ppi_section, "time");
    effector.time_attack = pSettings->r_float(ppi_section, "time_attack");
    effector.time_release = pSettings->r_float(ppi_section, "time_release");

    effector.ce_time = pSettings->r_float(ppi_section, "ce_time");
    effector.ce_amplitude = pSettings->r_float(ppi_section, "ce_amplitude");
    effector.ce_period_number = pSettings->r_float(ppi_section, "ce_period_number");
    effector.ce_power = pSettings->r_float(ppi_section, "ce_power");
}

void CBaseMonster::OnEvent(const GameEvent& event)
{
    inherited::OnEvent(event);
    CInventoryOwner::OnEvent(event);

    switch (event.type)
    {
    case GE_TRADE_BUY:
    case GE_OWNERSHIP_TAKE:
    {
        IGameObject* O = Level().Objects.net_Find(event.as<GameEvent::Object>().id);
        VERIFY(O);

        CGameObject* GO = smart_cast<CGameObject*>(O);
        CInventoryItem* pIItem = smart_cast<CInventoryItem*>(GO);
        VERIFY(inventory().CanTakeItem(pIItem));
        pIItem->m_ItemCurrPlace.type = eItemPlaceRuck;

        O->H_SetParent(this);
        inventory().Take(GO, true, true);
        break;
    }
    case GE_TRADE_SELL:
    case GE_OWNERSHIP_REJECT:
    {
        const auto& [id, just_before_destroy, position] = event.as<GameEvent::Release>();
        IGameObject* O = Level().Objects.net_Find(id);
        VERIFY(O);

        const bool dont_create_shell = (event.type == GE_TRADE_SELL) || just_before_destroy;

        O->SetTmpPreDestroy(just_before_destroy);
        if (inventory().DropItem(smart_cast<CGameObject*>(O), just_before_destroy, dont_create_shell) &&
            !O->getDestroy())
        {
            feel_touch_deny(O, g_body_heeds->dropped);
        }
        break;
    }

    case GE_KILL_SOMEONE:
        if (const CEntity* victim = smart_cast<CEntity*>(Level().Objects.net_Find(event.as<GameEvent::Object>().id)))
            on_kill_enemy(victim);
        break;
    }
}

// Lain: added
bool CBaseMonster::check_eated_corpse_draggable()
{
    const CEntity* p_corpse = EatedCorpse;
    if (!p_corpse || !p_corpse->Visual())
    {
        return false;
    }

    if (IKinematics* K = p_corpse->Visual()->dcast_PKinematics())
    {
        if (CInifile* ini = K->LL_UserData())
        {
            return ini->section_exist("capture_used_bones") && ini->line_exist("capture_used_bones", "bones");
        }
    }

    return false;
}

//-------------------------------------------------------------------
// CBaseMonster's  Atack on Move
//-------------------------------------------------------------------

bool CBaseMonster::can_attack_on_move() { return override_if_debug("aom_enabled", m_attack_on_move_params.enabled); }
float CBaseMonster::get_attack_on_move_max_go_close_time()
{
    return override_if_debug("aom_max_go_close_time", m_attack_on_move_params.max_go_close_time);
}

float CBaseMonster::get_attack_on_move_far_radius()
{
    float radius = override_if_debug("aom_far_radius", m_attack_on_move_params.far_radius);
    clamp(radius, 0.f, 100.f);
    return radius;
}

float CBaseMonster::get_attack_on_move_attack_radius()
{
    return override_if_debug("aom_attack_radius", m_attack_on_move_params.attack_radius);
}

float CBaseMonster::get_attack_on_move_update_side_period()
{
    return override_if_debug("aom_update_side_period", m_attack_on_move_params.update_side_period);
}

float CBaseMonster::get_attack_on_move_prediction_factor()
{
    return override_if_debug("aom_prediction_factor", m_attack_on_move_params.prediction_factor);
}

float CBaseMonster::get_attack_on_move_prepare_time()
{
    return override_if_debug("aom_prepare_time", m_attack_on_move_params.prepare_time);
}

CEntityAlive::Aura CBaseMonster::aura()
{
    return {m_psy_aura.calculate(), m_radiation_aura.calculate(), m_fire_aura.calculate()};
}
void CBaseMonster::play_detector_sound()
{
    m_psy_aura.play_detector_sound();
    m_radiation_aura.play_detector_sound();
    m_fire_aura.play_detector_sound();
}

bool CBaseMonster::is_jumping() { return m_com_manager.is_jumping(); }
void CBaseMonster::update_eyes_visibility()
{
    if (!m_left_eye_bone_name)
    {
        return;
    }

    IKinematics* const skeleton = smart_cast<IKinematics*>(Visual());
    if (!skeleton)
    {
        return;
    }

    u16 const left_eye_bone_id = skeleton->LL_BoneID(m_left_eye_bone_name);
    u16 const right_eye_bone_id = skeleton->LL_BoneID(m_right_eye_bone_name);

    R_ASSERT(left_eye_bone_id != u16(-1) && right_eye_bone_id != u16(-1));

    const bool eyes_visible = !g_Alive() || get_screen_space_coverage_diagonal() > g_body_heeds->eyes_shown;
    const auto subtree_has_visibility = [skeleton, eyes_visible](auto&& self, const u16 bone_id) -> bool
    {
        if (!!skeleton->LL_GetBoneVisible(bone_id) != eyes_visible)
            return false;

        for (const CBoneData* child : skeleton->LL_GetData(bone_id).children)
            if (!self(self, child->GetSelfID()))
                return false;

        return true;
    };

    bool visibility_changed = false;
    if (!subtree_has_visibility(subtree_has_visibility, left_eye_bone_id))
    {
        skeleton->LL_SetBoneVisible(left_eye_bone_id, eyes_visible, true);
        visibility_changed = true;
    }
    if (!subtree_has_visibility(subtree_has_visibility, right_eye_bone_id))
    {
        skeleton->LL_SetBoneVisible(right_eye_bone_id, eyes_visible, true);
        visibility_changed = true;
    }

    if (visibility_changed && eyes_visible)
    {
        skeleton->CalculateBones_Invalidate();
        skeleton->CalculateBones();
    }
}

float CBaseMonster::get_screen_space_coverage_diagonal()
{
    Fbox b = Visual()->getVisData().box;

    Fmatrix xform;
    xform.mul(Device.mFullTransform, XFORM());
    Fvector2 mn = {flt_max, flt_max}, mx = {flt_min, flt_min};

    for (u32 k = 0; k < 8; ++k)
    {
        Fvector p;
        b.getpoint(k, p);
        xform.transform(p);
        mn.x = std::min(mn.x, p.x);
        mn.y = std::min(mn.y, p.y);
        mx.x = std::max(mx.x, p.x);
        mx.y = std::max(mx.y, p.y);
    }

    float const width = mx.x - mn.x;
    float const height = mx.y - mn.y;

    float const average_diagonal = _sqrt(width * height);
    return average_diagonal;
}
