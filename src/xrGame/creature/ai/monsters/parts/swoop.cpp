// Copyright (c) 2026 Grizzly
// Released under the MIT licence, see License.txt
#include "StdAfx.h"

#include "creature/ai/monsters/parts/swoop.h"
#include "creature/ai/monsters/ai_monster_utils.h"
#include "creature/ai/monsters/basemonster/base_monster.h"
#include "creature/drives/fly_drive.h"
#include "creature/ai/monsters/control_animation.h"
#include "creature/ai/monsters/control_manager.h"
#include "creature/ai/monsters/monster_enemy_manager.h"
#include "creature/CustomMonster.h"
#include "object/Entity.h"
#include "object/entity_alive.h"
#include "creature/flight.h"
#include "object/GameObject.h"
#include "xrNav/FlightBody.h"
#include "xrCore/Tuning.h"

namespace
{
struct SwoopRules
{
    float impulse, height, angle, reach;
    Fvector2 angle_bounds;
    float settles;
    void Read(const Tuning::Section& in)
    {
        in(impulse, "impulse");
        in(height, "height");
        in(angle, "angle");
        in(reach, "reach");
        in(angle_bounds, "angle_bounds", 1.f, 89.f);
        in(settles, "settles", 0.001f);
    }
};
const Tuning::Table<SwoopRules> g_swoop{"engine_swoop"};
} // namespace

void Swoop::load(pcstr section)
{
    read_distance(section, "swoop_distance", m_min_distance, m_max_distance);
    read_delay(section, "swoop_delay", m_min_delay, m_max_delay);
    m_damage = pSettings->r_float(section, "swoop_damage");
    m_impulse = pSettings->read_if_exists<float>(section, "swoop_impulse", g_swoop->impulse);
    const Fvector2& angles = g_swoop->angle_bounds;
    m_plan = {
        .height = pSettings->read_if_exists<float>(section, "swoop_height", g_swoop->height),
        .angle = deg2rad(
            clampr(pSettings->read_if_exists<float>(section, "swoop_angle", g_swoop->angle), angles.x, angles.y)),
        .reach = pSettings->read_if_exists<float>(section, "swoop_reach", g_swoop->reach),
    };
    if (pSettings->line_exist(section, "sound_swoop"))
        m_cry.create(pSettings->r_string(section, "sound_swoop"), st_Effect, SOUND_TYPE_MONSTER_ATTACKING);
}

void Swoop::reinit()
{
    m_fly = body.drive_of<FlyDrive>();
    if (m_fly)
        m_plan.speed = m_fly->flyer().body.model.dive_speed;
    m_next = 0;
    m_prey_id = u16(-1);
    m_strikes = false;
}

const CEntityAlive* Swoop::prey_in_sight() const
{
    const CEntityAlive* const enemy = body.EnemyMan.get_enemy();
    return enemy && enemy->g_Alive() && body.EnemyMan.see_enemy_now() ? enemy : nullptr;
}

void Swoop::update()
{
    if (!m_fly || &body.drive() != m_fly || !body.g_Alive() || body.body_carried())
        return;
    CFlight& flight = m_fly->flyer();
    if (m_next > time() || !flight.in_air() || flight.attacks() || body.control().is_captured_pure())
        return;
    const CEntityAlive* const enemy = prey_in_sight();
    if (!enemy)
        return;
    const Fvector place = middle_of(*enemy);
    const float distance = place.distance_to(body.Position());
    if (distance < m_min_distance || distance > m_max_distance)
        return;

    m_next = time() + Random.randI(m_min_delay, std::max(m_max_delay, m_min_delay + 1));
    m_prey_id = enemy->ID();
    m_prey = {.position = place};
    flight.attack(m_plan, m_prey);
    m_cry.play_at_pos(&body, get_head_position(&body));
}

// It goes for the place he was last seen at.
void Swoop::update_frame()
{
    if (!m_fly || !body.g_Alive() || !m_fly->flyer().attacks())
    {
        m_strikes = false;
        return;
    }
    body.bump_lightly();
    CFlight& flight = m_fly->flyer();
    const CEntityAlive* const enemy = prey_in_sight();
    const bool same = enemy && enemy->ID() == m_prey_id;
    const float dt = body.client_update_fdelta();
    if (same && dt > EPS)
    {
        const Fvector place = middle_of(*enemy);
        const Fvector velocity = Fvector().sub(place, m_prey.position).div(dt);
        m_prey.velocity.lerp(Fvector(m_prey.velocity), velocity, std::min(dt / g_swoop->settles, 1.f));
        m_prey.position = place;
        flight.follow(m_prey);
    }
    if (flight.take_strike() && same)
    {
        m_strikes = true;
        m_nearest = flt_max;
        m_front.drop();
    }
    if (m_strikes)
        strike_at(same ? enemy : nullptr);
}

// By what of it meets him on its way past; out of reach of him it has missed.
void Swoop::strike_at(const CEntityAlive* const prey)
{
    if (!prey || middle_of(*prey).distance_to(body.Position()) > m_plan.reach + prey->Radius())
    {
        judged(false);
        return;
    }
    StrikeJudge& strikes = body.control().animation().strikes();
    const float gap = m_front.comes(body, strikes.ends(), *prey);
    m_nearest = std::min(m_nearest, gap);
    if (gap > strike::measure->tolerance || !strikes.reaches(*prey))
        return;
    judged(true);
    Fvector ahead{0.f, 0.f, 1.f};
    body.HitEntity(prey, m_damage, m_impulse, ahead);
}

void Swoop::judged(const bool hits)
{
    m_strikes = false;
    const BlendRef blend = body.control().animation().current_blend();
    strike::put_down(body, blend ? blend->motionID : MotionID(), blend ? blend->timeCurrent / blend->timeTotal : 1.f,
        m_nearest, hits);
}
