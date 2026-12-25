// Copyright (c) 2026 Grizzly
// Released under the MIT licence, see License.txt
#include "StdAfx.h"

#include "creature/ai/monsters/parts/psy_grip.h"
#include "creature/ai/monsters/ai_monster_utils.h"
#include "creature/ai/monsters/basemonster/base_monster.h"
#include "creature/ai/monsters/control_animation.h"
#include "creature/ai/monsters/control_combase.h"
#include "creature/ai/monsters/control_direction.h"
#include "creature/ai/monsters/control_manager.h"
#include "creature/ai/monsters/controlled_actor.h"
#include "player/Actor.h"
#include "player/ActorCondition.h"
#include "item/ActorEffector.h"
#include "object/CharacterPhysicsSupport.h"
#include "object/Level.h"
#include "object/PHMovementControl.h"
#include "item/HandsHold.h"
#include "xrEngine/CameraBase.h"
#include "creature/ai/monsters/control_com_defs.h"
#include "creature/ai/monsters/monster_enemy_manager.h"
#include "item/CameraEffector.h"
#include "Common/world/BodyFrame.h"
#include "object/creature_drive.h"
#include "creature/CustomMonster.h"
#include "object/Entity.h"
#include "object/entity_alive.h"
#include "object/GameObject.h"
#include "base/hit_immunity.h"
#include "item/HandsDirector.h"
#include "object/Screen.h"

class PsyGrip::Control final : public CControl_ComCustom<>
{
    using inherited = CControl_ComCustom<>;

    static constexpr u32 motion_count = 4;

    MotionID m_motions[motion_count];
    u32 m_motion{};
    bool m_has_motions{};

    float m_damage{};
    float m_nearest{}; // m to the player
    u32 m_sight{}; // ms, how long it has to see him before
    u32 m_rest{}; // ms, between two grips
    u32 m_last{};

    CControlledActor m_held;
    HandsHold m_hands; // of the player

    shared_str m_particles;
    ref_sound m_strike;
    ref_sound m_prepare;
    ref_sound m_start;
    ref_sound m_pull;
    ref_sound m_hit_left;
    ref_sound m_hit_right;

public:
    void load(pcstr section) override;
    void reinit() override;
    bool check_start_conditions() override;
    void on_event(ControlCom::EEventType type, ControlCom::IEventData* data) override;

    [[nodiscard]] bool wants() const;
    void break_off();

private:
    void activate() override;
    void deactivate() override;

    void play();
    void turn_to(const CActor& actor);
    [[nodiscard]] bool may_seize() const;
    void seize();
    void strike();
    void let_go();
    void flash();
    void quiet();
};

namespace
{
constexpr float turn_speed = 3.f; // rad/s

void create(ref_sound& sound, pcstr section, pcstr line, pcstr otherwise)
{
    sound.create(pSettings->read_if_exists<pcstr>(section, line, otherwise), st_Effect, sg_SourceType);
}

void play_in_head(ref_sound& sound, float side = 0.f)
{
    sound.play_at_pos(Actor(), Fvector().set(side, 0.f, _abs(side)), sm_2D);
}

void silence(ref_sound& sound)
{
    if (sound._feedback())
        sound.stop();
}
} // namespace

void PsyGrip::Control::load(pcstr section)
{
    inherited::load(section);

    m_damage = pSettings->r_float(section, "tube_damage");
    m_nearest = pSettings->read_if_exists<float>(section, "tube_condition_min_distance", 10.f);
    m_sight = pSettings->read_if_exists<u32>(section, "tube_condition_see_duration", 50);
    m_rest = pSettings->read_if_exists<u32>(section, "tube_condition_min_delay", 10000);
    m_particles = pSettings->r_string(section, "Control_Hit");
    m_strike.create(pSettings->r_string(section, "sound_control_hit"), st_Effect, SOUND_TYPE_WORLD);

#define SOUND_OF_CONTROLLER(name) "monsters" DELIMITER "controller" DELIMITER name
    create(m_prepare, section, "sound_tube_prepare", SOUND_OF_CONTROLLER("controller_tube_prepare"));
    create(m_start, section, "sound_tube_start", SOUND_OF_CONTROLLER("controller_first_hit"));
    create(m_pull, section, "sound_tube_pull", SOUND_OF_CONTROLLER("controller_whoosh"));
    create(m_hit_left, section, "sound_tube_hit_left", SOUND_OF_CONTROLLER("controller_final_hit_l"));
    create(m_hit_right, section, "sound_tube_hit_right", SOUND_OF_CONTROLLER("controller_final_hit_r"));
#undef SOUND_OF_CONTROLLER
}

void PsyGrip::Control::reinit()
{
    inherited::reinit();
    m_held.reinit();
    m_hands.give_back();
    m_last = 0;
    m_motion = 0;

    IKinematicsAnimated* const model = smart_cast<IKinematicsAnimated*>(m_object->Visual());
    m_has_motions = model;
    for (u32 i = 0; i < motion_count && m_has_motions; ++i)
    {
        string32 name;
        xr_sprintf(name, "psy_attack_%u", i);
        m_motions[i] = model->ID_Cycle_Safe(name);
        m_has_motions = m_motions[i].valid();
    }
}

bool PsyGrip::Control::check_start_conditions()
{
    const CActor* const actor = Actor();
    return m_has_motions && actor && !is_active() && !m_man->is_captured_pure() &&
        !Actor()->Cameras().GetCamEffector(eCEControllerPsyHit) && m_object->EnemyMan.see_enemy_now(actor) &&
        m_last + m_rest < Device.dwTimeGlobal && m_object->Position().distance_to(actor->Position()) >= m_nearest;
}

bool PsyGrip::Control::wants() const
{
    const CMonsterEnemyManager& enemies = m_object->EnemyMan;
    return enemies.get_enemy() && enemies.see_enemy_duration() >= m_sight &&
        enemies.known_position().distance_to(m_object->Position()) >= m_nearest;
}

void PsyGrip::Control::activate()
{
    m_man->capture_pure(this);
    m_man->subscribe(this, ControlCom::eventAnimationEnd);
    m_man->path_stop(this);
    m_man->move_stop(this);

    turn_to(*Actor());
    m_motion = 0;
    play();
    play_in_head(m_prepare);
}

void PsyGrip::Control::deactivate()
{
    m_man->release_pure(this);
    m_man->unsubscribe(this, ControlCom::eventAnimationEnd);

    m_hands.give_back();
    quiet();
    silence(m_prepare);
}

void PsyGrip::Control::on_event(ControlCom::EEventType type, ControlCom::IEventData* /*data*/)
{
    if (type != ControlCom::eventAnimationEnd)
        return;

    if (++m_motion == motion_count)
    {
        m_man->deactivate(this);
        return;
    }
    play();
    switch (m_motion)
    {
    case 1: seize(); break;
    case 2: quiet(); break;
    case 3: strike(); break;
    }
}

void PsyGrip::Control::play()
{
    SControlAnimationData* const motion = (SControlAnimationData*)m_man->data(this, ControlCom::eControlAnimation);
    if (!motion)
        return;
    motion->global.set_motion(m_motions[m_motion]);
    motion->global.actual = false;
}

void PsyGrip::Control::turn_to(const CActor& actor)
{
    SControlDirectionData* const turn = (SControlDirectionData*)m_man->data(this, ControlCom::eControlDir);
    if (!turn)
        return;
    turn->heading.target_speed = turn_speed;
    turn->heading.target_angle = m_man->direction().angle_to_target(actor.Position());
}

bool PsyGrip::Control::may_seize() const
{
    static constexpr float nearer = 2.f; // m, he may have come by so much meanwhile

    const CActor* const actor = Actor();
    return actor && actor->g_Alive() && m_object->g_Alive() && m_object->EnemyMan.is_enemy(actor) &&
        m_object->Position().distance_to_xz(actor->Position()) >= m_nearest - nearer &&
        m_object->EnemyMan.see_enemy_now(actor);
}

void PsyGrip::Control::seize()
{
    static constexpr float face = 1.2f; // m over the feet of the creature
    static constexpr float stops_before = 4.8f; // m
    static constexpr float narrowest = 10.f; // degrees of the view
    static constexpr float throws_back = 530.f; // m/s, of the impulse

    if (!may_seize())
    {
        m_man->deactivate(this);
        return;
    }

    screen::show_hands(false);
    m_held.install();
    m_held.dont_need_turn();

    // The better he bears it the less he is drawn.
    CActor& actor = *Actor();
    const float share = actor.conditions().GetHitImmunity(ALife::eHitTypeTelepatic);
    const Fvector from = actor.cam_Active()->pose.position;
    Fvector to = Fvector().mad(m_object->Position(), m_object->drive().frame().up, face);
    Fvector way = Fvector().sub(to, from);
    const float length = way.magnitude();
    way.normalize();
    to.mad(from, way, 0.01f + share * (length - stops_before));
    actor.Cameras().AddCamEffector(xr_new<CControllerPsyHitCamEffector>(eCEControllerPsyHit, from, to,
        m_man->animation().motion_time(m_motions[1], m_object->Visual()), g_fov, g_fov - (g_fov - narrowest) * share));

    flash();

    float heading, pitch;
    way.sub(from, to).normalize().getHP(heading, pitch);
    way.setHP(heading, pitch + PI_DIV_3);
    actor.character_physics_support()->movement()->ApplyImpulse(way, actor.GetMass() * throws_back);

    silence(m_prepare);
    play_in_head(m_start);
    play_in_head(m_pull);

    m_hands.take({.owner = hands::Owner::Beast});

    turn_to(actor);
}

void PsyGrip::Control::strike()
{
    flash();
    play_in_head(m_hit_left, -1.f);
    play_in_head(m_hit_right, 1.f);
    m_object->Hit_Psy(Actor(), m_damage);
    m_last = Device.dwTimeGlobal;
    let_go();
}

void PsyGrip::Control::let_go()
{
    screen::show_hands(true);
    if (m_held.is_controlling())
        m_held.release();
    if (Actor() && Actor()->Cameras().GetCamEffector(eCEControllerPsyHit))
        Actor()->Cameras().RemoveCamEffector(eCEControllerPsyHit);
}

void PsyGrip::Control::break_off()
{
    if (!is_active())
        return;
    let_go();
    m_man->deactivate(this);
}

void PsyGrip::Control::flash()
{
    CEntityAlive* const enemy = const_cast<CEntityAlive*>(m_object->EnemyMan.get_enemy());
    if (!enemy || !m_object->EnemyMan.see_enemy_now())
        return;

    const Fvector from = get_head_position(m_object);
    Fvector to = get_head_position(enemy);
    to.y -= 0.5f;
    m_object->PlayParticles(m_particles, from, Fvector().sub(to, from).normalize());

    silence(m_strike);
    const Fvector over = Fvector().set(enemy->Position()).add(Fvector().set(0.f, 1.5f, 0.f));
    m_strike.play_at_pos(enemy, over);
}

void PsyGrip::Control::quiet()
{
    silence(m_start);
    silence(m_pull);
}

PsyGrip::PsyGrip(CBaseMonster& body) : CreaturePart(body), m_control(xr_make_unique<Control>())
{
    body.control().add(m_control.get(), ControlCom::eComCustom1);
}

PsyGrip::~PsyGrip() = default;

void PsyGrip::update()
{
    if (body.g_Alive() && m_control->wants() && m_control->check_start_conditions())
        body.control().activate(ControlCom::eComCustom1);
}

void PsyGrip::on_destroy() { m_control->break_off(); }
void PsyGrip::on_death() { m_control->break_off(); }
