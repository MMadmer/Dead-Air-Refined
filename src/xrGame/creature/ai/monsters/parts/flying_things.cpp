// Copyright (c) 2026 Grizzly
// Released under the MIT licence, see License.txt
#include "StdAfx.h"

#include "creature/ai/monsters/parts/flying_things.h"
#include "creature/ai/monsters/ai_monster_utils.h"
#include "creature/ai/monsters/basemonster/base_monster.h"
#include "creature/ai/monsters/parts/detection.h"
#include "player/Actor.h"
#include "item/inventory_item.h"
#include "object/Level.h"
#include "object/PhysicsShellHolder.h"
#include "xrPhysics/IColisiondamageInfo.h"
#include "xrPhysics/PhysicsShell.h"
#include "creature/ai/monsters/telekinetic_object.h"
#include "creature/CustomMonster.h"
#include "object/Entity.h"
#include "object/GameObject.h"
#include "xrCDB/xr_area.h"
#include "xrCDB/xr_collide_defs.h"
#include "xrEngine/IGame_Level.h"
#include "xrCore/Tuning.h"

namespace
{
struct FlyingThingsRules
{
    float reach, radius, lightest, heaviest;
    u32 count, rests, holds, between_raises, between_throws, longest;
    float height, raise_speed, throw_speed, damage, blow_from;
    void Read(const Tuning::Section& in)
    {
        in(reach, "reach");
        in(radius, "radius");
        in(lightest, "lightest");
        in(heaviest, "heaviest");
        in(count, "count");
        in(rests, "rests");
        in(holds, "holds");
        in(between_raises, "between_raises");
        in(between_throws, "between_throws");
        in(longest, "longest");
        in(height, "height");
        in(raise_speed, "raise_speed");
        in(throw_speed, "throw_speed", 0.01f);
        in(damage, "damage");
        in(blow_from, "blow_from");
    }
};
const Tuning::Table<FlyingThingsRules> g_flying_things{"engine_flying_things"};

// The first blow a thrown thing deals is worth so much, whatever the thing is.
struct ThrownBlow final : ICollisionHitCallback
{
    CPhysicsShellHolder* const thing;
    const float damage;

    ThrownBlow(CPhysicsShellHolder* thing, float damage) : thing(thing), damage(damage) {}

    void call(IPhysicsShellHolder* /*struck*/, float min_cs, float /*max_cs*/, float& cs, float& hl,
        ICollisionDamageInfo* info) override
    {
        if (cs > min_cs * g_flying_things->blow_from)
            hl = damage;
        if (info)
            info->SetInitiated();
        // The thing owns the callback and destroys it here.
        thing->set_collision_hit_callback(nullptr);
    }
};
} // namespace

void FlyingThings::load(pcstr section)
{
    m_reach = pSettings->read_if_exists<float>(section, "Tele_Distance", g_flying_things->reach);
    m_radius = pSettings->read_if_exists<float>(section, "Tele_Find_Radius", g_flying_things->radius);
    m_lightest = pSettings->read_if_exists<float>(section, "Tele_Object_Min_Mass", g_flying_things->lightest);
    m_heaviest = pSettings->read_if_exists<float>(section, "Tele_Object_Max_Mass", g_flying_things->heaviest);
    m_most = pSettings->read_if_exists<u32>(section, "Tele_Object_Count", g_flying_things->count);
    m_rests = pSettings->read_if_exists<u32>(section, "Tele_Wait_Time", g_flying_things->rests);
    m_holds = pSettings->read_if_exists<u32>(section, "Tele_Hold_Time", g_flying_things->holds);
    m_between_raises =
        pSettings->read_if_exists<u32>(
            section, "Tele_Delay_Between_Objects_Raise_Time", g_flying_things->between_raises);
    m_between_throws =
        pSettings->read_if_exists<u32>(section, "Tele_Delay_Between_Objects_Time", g_flying_things->between_throws);
    m_longest = pSettings->read_if_exists<u32>(section, "Tele_Time_Object_Keep", g_flying_things->longest);
    m_height = pSettings->read_if_exists<float>(section, "Tele_Object_Height", g_flying_things->height);
    m_raise_speed = pSettings->read_if_exists<float>(section, "Tele_Raise_Speed", g_flying_things->raise_speed);
    m_throw_speed = pSettings->read_if_exists<float>(section, "Tele_Fly_Velocity", g_flying_things->throw_speed);
    m_damage = pSettings->read_if_exists<float>(section, "Tele_Collision_Damage", g_flying_things->damage);
    m_hold_sound.create(pSettings->r_string(section, "sound_tele_hold"), st_Effect, SOUND_TYPE_WORLD);
    m_throw_sound.create(pSettings->r_string(section, "sound_tele_throw"), st_Effect, SOUND_TYPE_WORLD);
}

void FlyingThings::reinit()
{
    m_stage = Stage::Rests;
    m_since = 0;
    m_pause = 0;
}

void FlyingThings::update()
{
    m_held.schedule_update();
    if (body.g_Alive() && Detection::has_found_player(body) &&
        Actor()->Position().distance_to(body.Position()) <= m_reach)
    {
        go_on();
    }
}

void FlyingThings::go_on()
{
    const u32 now = Device.dwTimeGlobal;
    switch (m_stage)
    {
    case Stage::Rests:
        if (m_since + m_rests < now)
        {
            m_pause = 0;
            m_stage = Stage::Raises;
        }
        break;
    case Stage::Raises:
        if (m_since + m_pause < now)
        {
            if (!raise())
                m_stage = Stage::Holds;
            m_since = now;
            m_pause = m_between_raises / 2 + ::Random.randI(m_between_raises / 2);
        }
        if (m_stage == Stage::Raises && m_held.get_objects_count() >= m_most)
        {
            m_stage = Stage::Holds;
            m_since = now;
        }
        break;
    case Stage::Holds:
        if (m_since + m_holds > now)
            break;
        m_since = now;
        m_pause = 0;
        m_stage = Stage::Throws;
        [[fallthrough]];
    case Stage::Throws:
        if (m_since + m_pause < now)
        {
            throw_one();
            m_since = now;
            m_pause = m_between_throws / 2 + ::Random.randI(m_between_throws / 2);
        }
        if (m_held.get_objects_count() == 0)
        {
            m_stage = Stage::Rests;
            m_since = now;
        }
        break;
    }
}

bool FlyingThings::fits(const CPhysicsShellHolder& thing) const
{
    CPhysicsShell* const shell = thing.m_pPhysicsShell;
    if (!shell || !shell->isActive() || !shell->get_ApplyByGravity())
        return false;
    const float mass = shell->getMass();
    return mass >= m_lightest && mass <= m_heaviest;
}

bool FlyingThings::sees_player(CPhysicsShellHolder& thing) const
{
    Fvector from;
    thing.Center(from);

    const auto open = [&](const Fvector& target) {
        Fvector direction;
        direction.sub(target, from);
        const float range = direction.magnitude();
        if (range < 0.0001f)
            return false;
        direction.normalize();
        collide::rq_result met;
        return Level().ObjectSpace.RayPick(from, direction, range, collide::rqtBoth, met, &thing) && met.O == Actor();
    };

    Fvector middle;
    Actor()->Center(middle);
    return open(middle) || open(get_head_position(Actor()));
}

// The thing nearest to the player of those round him, round the creature and half way between them.
bool FlyingThings::raise()
{
    const Fvector& player = Actor()->Position();
    Fvector half_way;
    half_way.lerp(body.Position(), player, 0.5f);

    CPhysicsShellHolder* best{};
    float best_distance = flt_max;
    for (const Fvector& place : {player, body.Position(), half_way})
    {
        m_near.clear();
        Level().ObjectSpace.GetNearest(m_near, place, m_radius, nullptr);
        for (IGameObject* const object : m_near)
        {
            CPhysicsShellHolder* const thing = smart_cast<CPhysicsShellHolder*>(object);
            if (!thing || thing == &body || !fits(*thing))
                continue;
            const float distance = player.distance_to(thing->Position());
            if (distance >= best_distance || smart_cast<CCustomMonster*>(object) || m_held.is_active_object(thing) ||
                (thing->spawn_ini() && thing->spawn_ini()->section_exist("ph_heavy")) || is_quest_item(object) ||
                !sees_player(*thing))
            {
                continue;
            }
            best = thing;
            best_distance = distance;
        }
    }
    if (!best)
        return false;

    if (CTelekineticObject* const taken = m_held.activate(best, m_raise_speed, m_height, m_longest, false))
        taken->set_sound(m_hold_sound, m_throw_sound);
    return true;
}

void FlyingThings::throw_one()
{
    for (u32 index = 0; index < m_held.get_objects_total_count(); ++index)
    {
        CTelekineticObject& held = *m_held.get_object_by_index(index);
        CPhysicsShellHolder* const thing = held.get_object();
        if (!thing || (held.get_state() != TS_Raise && held.get_state() != TS_Keep))
            continue;

        const Fvector target = get_head_position(Actor());
        thing->set_collision_hit_callback(xr_new<ThrownBlow>(thing, m_damage));
        m_held.fire_t(thing, target, thing->Position().distance_to(target) / m_throw_speed);
        return;
    }
}
