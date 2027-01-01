// Copyright (c) 2026 Grizzly
// Released under the MIT licence, see License.txt
#include "StdAfx.h"

#include "creature/ai/monsters/parts/flames.h"
#include "creature/ai/monsters/ai_monster_utils.h"
#include "creature/ai/monsters/basemonster/base_monster.h"
#include "creature/ai/monsters/parts/detection.h"
#include "player/Actor.h"
#include "base/ai_space.h"
#include "base/Hit.h"
#include "object/Level.h"
#include "object/ParticlesObject.h"
#include "xrAICore/Navigation/ai_object_location.h"
#include "xrAICore/Navigation/level_graph.h"
#include "creature/ai/monsters/control_manager.h"
#include "object/Entity.h"
#include "base/game_event.h"
#include "object/GameObject.h"
#include "creature/movement_manager.h"
#include "xrCDB/xr_area.h"
#include "xrCDB/xr_collide_defs.h"
#include "xrEngine/IGame_Level.h"
#include "xrCore/Tuning.h"
#include "creature/ai/monsters/states/monster_ways.h"

namespace
{
struct FlameRules
{
    u32 attempts;
    void Read(const Tuning::Section& in)
    {
        in(attempts, "attempts");
    }
};
const Tuning::Table<FlameRules> g_flames{"engine_flames"};
} // namespace

void Flames::load(pcstr section)
{
    m_sound.create(pSettings->r_string(section, "flame_sound"), st_Effect, SOUND_TYPE_WORLD);
    m_particles_gather = pSettings->r_string(section, "flame_particles_prepare");
    m_particles_burn = pSettings->r_string(section, "flame_particles_fire");
    m_particles_over = pSettings->r_string(section, "flame_particles_stop");

    m_gathers = pSettings->r_u32(section, "flame_fire_time_delay");
    m_burns = pSettings->r_u32(section, "flame_fire_time_play");
    m_length = pSettings->r_float(section, "flame_length");
    m_power = pSettings->r_float(section, "flame_hit_value");
    m_strikes_every = pSettings->r_u32(section, "flame_hit_delay");

    m_most = pSettings->r_u32(section, "flames_count");
    m_every = pSettings->r_u32(section, "flames_delay");
    m_reach = pSettings->r_float(section, "flame_aura_radius");
    m_distance = {pSettings->r_float(section, "flame_min_dist"), pSettings->r_float(section, "flame_max_dist")};
    m_height = {pSettings->r_float(section, "flame_min_height"), pSettings->r_float(section, "flame_max_height")};
}

void Flames::on_destroy()
{
    for (Flame& flame : m_flames)
    {
        flame.sound.stop();
        if (flame.particles)
            CParticlesObject::Destroy(flame.particles);
    }
    m_flames.clear();
    m_last = 0;
}

void Flames::update()
{
    std::erase_if(m_flames, [](const Flame& flame) { return flame.stage == Stage::Over; });
    for (Flame& flame : m_flames)
        go_on(flame);

    if (!body.g_Alive() || m_flames.size() >= m_most || m_last + m_every >= Device.dwTimeGlobal ||
        !Detection::has_found_player(body))
    {
        return;
    }

    const Fvector& player = Actor()->Position();
    if (player.distance_to(body.Position()) < m_reach && body.control().path_builder().accessible(player))
        light();
}

void Flames::go_on(Flame& flame)
{
    const u32 now = Device.dwTimeGlobal;
    if (flame.stage == Stage::Gathers)
    {
        if (flame.since + m_gathers < now)
            enter(flame, Stage::Burns);
    }
    else if (flame.since + m_burns < now)
        enter(flame, Stage::Over);
    else if (flame.struck_at + m_strikes_every < now)
        strike(flame);
}

void Flames::enter(Flame& flame, Stage stage)
{
    flame.stage = stage;
    flame.since = Device.dwTimeGlobal;

    switch (stage)
    {
    case Stage::Gathers: body.PlayParticles(m_particles_gather, flame.place, flame.direction, true); break;
    case Stage::Burns:
        flame.particles = body.PlayParticles(m_particles_burn, flame.place, flame.direction, false);
        break;
    case Stage::Over:
        if (flame.particles)
            CParticlesObject::Destroy(flame.particles);
        body.PlayParticles(m_particles_over, flame.place, flame.direction, true);
        break;
    }
}

void Flames::strike(Flame& flame)
{
    CActor* const player = Actor();
    collide::rq_result met;
    if (!player ||
        !Level().ObjectSpace.RayPick(flame.place, flame.direction, m_length, collide::rqtBoth, met, nullptr) ||
        met.O != player || met.range >= m_length)
    {
        return;
    }

    SHit hit;
    hit.whoID = body.ID();
    hit.weaponID = body.ID();
    hit.dir = flame.direction;
    hit.power = m_power - m_power * met.range / m_length;
    hit.boneID = BI_NONE;
    hit.p_in_bone_space = {};
    hit.impulse = 0.f;
    hit.hit_type = ALife::eHitTypeBurn;
    Level().Post(GameEvent::Hit(player->ID(), hit));
    flame.struck_at = Device.dwTimeGlobal;
}

void Flames::light()
{
    Fvector place;
    if (!find_place(place))
        return;

    Flame& flame = m_flames.emplace_back();
    flame.place = place;
    flame.direction.sub(get_head_position(Actor()), place).normalize();
    flame.particles = nullptr;
    flame.struck_at = 0;
    flame.sound.clone(m_sound, st_Effect, SOUND_TYPE_WORLD);
    flame.sound.play_at_pos(&body, place);
    enter(flame, Stage::Gathers);
    m_last = Device.dwTimeGlobal;
}

bool Flames::find_place(Fvector& place) const
{
    const CActor& player = *Actor();
    const CLevelGraph& graph = ai().level_graph();
    const u32 vertex = player.ai_location().level_vertex_id();
    const Fvector from = graph.vertex_position(vertex);

    const auto along = [&](float heading, float pitch) {
        Fvector direction;
        direction.setHP(heading, pitch).normalize();
        Fvector to;
        to.mad(from, direction, m_distance.any());
        const u32 found = graph.check_position_in_direction(vertex, from, to);
        if (found == u32(-1))
            return false;
        place = graph.vertex_position(found);
        place.y += m_height.any();
        return true;
    };

    for (u32 attempt = 0; attempt < g_flames->attempts; ++attempt)
    {
        const float pitch = player.Direction().getP();
        if (along(::Random.randF(0.f, PI_MUL_2), pitch))
            return true;
    }
    const float cover_step = deg2rad(g_monster_ways->cover_step);
    return along(graph.vertex_high_cover_angle(vertex, cover_step, std::less<float>()) + PI, 0.f);
}
