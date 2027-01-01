// Copyright (c) 2026 Grizzly
// Released under the MIT licence, see License.txt
#include "StdAfx.h"

#include "creature/ai/monsters/parts/detection.h"
#include "creature/ai/monsters/basemonster/base_monster.h"
#include "player/Actor.h"
#include "player/ActorCondition.h"
#include "item/ActorEffector.h"
#include "item/CameraEffector.h"
#include "base/Hit.h"
#include "creature/ai/monsters/monster_enemy_manager.h"
#include "object/Entity.h"
#include "object/GameObject.h"
#include "base/hit_immunity.h"
#include "object/IPlayer.h"
#include "xrCore/Tuning.h"

namespace
{
struct PsyDetection
{
    float near_factor, far_factor, range, speed_power, loses, comes, found, most, longest_gap, gain, shown_from;
    void Read(const Tuning::Section& in)
    {
        in(near_factor, "near_factor");
        in(far_factor, "far_factor");
        in(range, "range");
        in(speed_power, "speed_power");
        in(loses, "loses");
        in(comes, "comes");
        in(found, "found", 0.001f);
        in(most, "most");
        in(longest_gap, "longest_gap");
        in(gain, "gain");
        in(shown_from, "shown_from");
    }
};
const Tuning::Table<PsyDetection> g_psy_detection{"engine_psy_detection"};
} // namespace

void SetActorVisibility(u16 who, float value);

void Detection::load(pcstr section)
{
    m_picture = pSettings->read_if_exists<pcstr>(section, "detection_pp_effector_name", nullptr);
    m_near_factor =
        pSettings->read_if_exists<float>(section, "detection_near_range_factor", g_psy_detection->near_factor);
    m_far_factor = pSettings->read_if_exists<float>(section, "detection_far_range_factor", g_psy_detection->far_factor);
    m_range = pSettings->read_if_exists<float>(section, "detection_far_range", g_psy_detection->range);
    m_speed_power = pSettings->read_if_exists<float>(section, "detection_speed_factor", g_psy_detection->speed_power);
    m_loses = pSettings->read_if_exists<float>(section, "detection_loose_speed", g_psy_detection->loses);
    m_comes = pSettings->read_if_exists<float>(section, "detection_fly_around_level", g_psy_detection->comes);
    m_found = pSettings->read_if_exists<float>(section, "detection_success_level", g_psy_detection->found);
    m_most = pSettings->read_if_exists<float>(section, "detection_max_level", g_psy_detection->most);
}

void Detection::reinit()
{
    m_level = 0.f;
    m_felt_at = 0;
    m_ignores_player = false;
}

bool Detection::works() const { return body.g_Alive() && Actor() && Actor()->g_Alive(); }

float Detection::share() const { return clampr(m_level / m_found, 0.f, 1.f); }

void Detection::update()
{
    if (!works())
        take_picture_off();
}

void Detection::begin_frame()
{
    if (!works())
    {
        take_picture_off();
        return;
    }

    feel();
    SetActorVisibility(body.ID(), share());

    if (m_level > g_psy_detection->shown_from)
        show_picture();
    else
        take_picture_off();
}

void Detection::feel()
{
    CActor& player = *Actor();
    const Fvector place = player.Position();
    const float distance = place.distance_to(body.Position());
    const float passed = float(Device.dwTimeGlobal - std::exchange(m_felt_at, Device.dwTimeGlobal)) / 1000.f;

    if (!m_ignores_player && passed > 0.f && passed < g_psy_detection->longest_gap && distance < m_range)
    {
        const float away = distance / m_range;
        const float nearness = away * m_far_factor + (1.f - away) * m_near_factor;
        const float speed = std::pow(1.f + m_player_was.distance_to(place) / passed, m_speed_power) - 1.f;
        const float openness = player.conditions().GetHitImmunity(ALife::eHitTypeTelepatic);
        m_level += passed * g_psy_detection->gain * openness * nearness * speed;
    }
    m_level = clampr(m_level - passed * m_loses, 0.f, m_most);

    if (passed != 0.f)
        m_player_was = place;
}

void Detection::show_picture()
{
    if (m_picture_id || m_picture.empty())
        return;

    // Each of those that feel him at once has a picture of its own.
    m_picture_id = effPoltergeistTeleDetectStartEffect;
    while (Actor()->Cameras().GetPPEffector(EEffectorPPType(m_picture_id)))
        ++m_picture_id;
    AddEffector(the_player()->Cameras(), m_picture_id, m_picture, MakeDelegate<&Detection::share>(this));
}

void Detection::take_picture_off()
{
    if (m_picture_id && Actor())
        RemoveEffector(the_player()->Cameras(), m_picture_id);
    m_picture_id = 0;
}

void Detection::begin_hit(const SHit& hit)
{
    if (hit.who && hit.who == Actor())
        m_level = m_most;
}

bool Detection::has_found_player(const CBaseMonster& creature)
{
    const CActor* const player = Actor();
    if (!player)
        return false;
    if (const Detection* const sense = creature.part<Detection>())
        return !sense->m_ignores_player && sense->m_level >= sense->m_found;
    return creature.EnemyMan.get_enemy() == player;
}
