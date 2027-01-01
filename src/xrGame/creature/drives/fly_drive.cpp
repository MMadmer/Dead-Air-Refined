// Copyright (c) 2026 Grizzly
// Released under the MIT licence, see License.txt
#include "StdAfx.h"

#include "creature/drives/fly_drive.h"
#include "creature/CustomMonster.h"
#include "base/ai_space.h"
#include "object/carried_sounds.h"
#include "creature/detail_path_manager.h"
#include "creature/memory_manager.h"
#include "creature/enemy_manager.h"
#include "creature/movement_manager.h"
#include "xrAICore/Navigation/ai_object_location.h"
#include "xrAICore/Navigation/level_graph.h"
#include "base/ai_monster_space.h"
#include "Common/world/BodyFrame.h"
#include "object/creature_drive.h"
#include "object/Entity.h"
#include "object/GameObject.h"
#include "xrNav/Path.h"
#include "creature/drives/drives_data.h"

namespace
{
// configs\engine\creature_drives.ltx; metres, seconds and radians
struct FlyData
{
    float thrust;
    float thrust_least;
    float speed;
    float speed_least;
    float turn;
    float turn_least;
    float low_height;
    float height;
    float weight;
    float upkeep;
    float lift;
    float steepest_bank;
    float turn_time;
    float climb;
    float steepest;
    float slowest_most;
    float dive;
    float half_height;
    float comes_to_end;
    float way_lost_for;
    float perch_delay;
    float flies_high_from;
    float hangs_under;
    float hangs_within;
    float seat_within;
    float leans_at;

    void Read(const Tuning::Section& in)
    {
        in(thrust, "thrust");
        in(thrust_least, "thrust_least", EPS_L);
        in(speed, "speed");
        in(speed_least, "speed_least", EPS_L);
        in(turn, "turn");
        in(turn_least, "turn_least", EPS_L);
        in(low_height, "low_height");
        in(height, "height");
        in(weight, "weight");
        in(upkeep, "upkeep");
        in(lift, "lift");
        in(steepest_bank, "steepest_bank");
        in(turn_time, "turn_time");
        in(climb, "climb");
        in(steepest, "steepest");
        in(slowest_most, "slowest_most");
        in(dive, "dive");
        in(half_height, "half_height");
        in(comes_to_end, "comes_to_end");
        in(way_lost_for, "way_lost_for");
        in(perch_delay, "perch_delay");
        in(flies_high_from, "flies_high_from");
        in(hangs_under, "hangs_under");
        in(hangs_within, "hangs_within");
        in(seat_within, "seat_within");
        in(leans_at, "leans_at", EPS_L);
    }
};
const Tuning::Table<FlyData> g_fly{"engine_drives_fly"};
} // namespace

void FlyDrive::load(pcstr section)
{
    const auto number = [section](pcstr key, const float usual) {
        return pSettings->read_if_exists<float>(section, key, usual);
    };
    const float thrust = std::max(number("fly_thrust", g_fly->thrust), g_fly->thrust_least);
    m_flight.body.model = {
        .fastest = std::max(number("fly_speed", g_fly->speed), g_fly->speed_least),
        .slowest = std::max(number("fly_slowest_speed", 0.f), 0.f),
        .thrust = thrust,
        .brake = thrust,
        .weight = g_fly->weight * thrust,
        .upkeep = g_fly->upkeep,
        .turn = {.still = std::max(number("fly_turn", g_fly->turn), g_fly->turn_least)},
        .lift = g_fly->lift * Nav::FlightModel::gravity,
        .steepest_bank = g_fly->steepest_bank,
        .turn_time = g_fly->turn_time,
        .climb = {.still = g_fly->climb},
        .steepest = g_fly->steepest,
    };
    Nav::FlightModel& model = m_flight.body.model;
    model.slowest = std::min(model.slowest, g_fly->slowest_most * model.fastest);
    model.dive_speed = g_fly->dive * model.fastest;

    m_low = std::max(number("fly_low_height", g_fly->low_height), 0.f);
    m_height = std::max(number("fly_height", g_fly->height), m_low);
    m_perch_range = number("perch_range", 0.f);

    if (pSettings->line_exist(section, "fly_sound"))
    {
        m_sound.create(pSettings->r_string(section, "fly_sound"), SOUND_TYPE_MONSTER_STEP);
        m_numbers = FlightNumbers(m_sound);
    }
}

Fvector FlyDrive::ground(const Fvector& below) const
{
    const CLevelGraph& graph = ai().level_graph();
    const u32 node = body.ai_location().level_vertex_id();
    if (!graph.valid_vertex_id(node))
        return below;
    return graph.inside(node, below) ? Fvector{below.x, graph.vertex_plane_y(node, below.x, below.z), below.z} :
                                       graph.vertex_position(node);
}

void FlyDrive::begin(const bool flies)
{
    Fvector place = body.Position();
    if (flies)
        place.y = std::max(place.y, ground(place).y + m_low);
    float heading, pitch, bank;
    body.XFORM().getHPB(heading, pitch, bank);
    m_flight.body.place(place, heading, 0.f, flies ? m_flight.body.model.slowest : 0.f);
    m_flight.begin({body.Radius(), body.Radius() * g_fly->half_height}, flies);
    m_comes_down = false;
    m_rests = false;
    m_rested = 0.f;
    m_stop.reset();
}

void FlyDrive::reinit()
{
    gone();
    GroundDrive::reinit();
}

void FlyDrive::spawned()
{
    leave_physics();
    if (body.g_Alive())
        begin(true);
}

void FlyDrive::enter()
{
    leave_physics();
    begin(false);
}

void FlyDrive::placed()
{
    if (body.g_Alive())
        begin(true);
}

void FlyDrive::gone()
{
    m_flight.end();
    m_end.reset();
    m_sound.stop();
    m_sounds = false;
}

void FlyDrive::update()
{
    GroundDrive::update();
    m_flight.turn(body);
    if (m_end && m_flight.leads_nowhere())
        leads_nowhere_to(*m_end);

    const bool idles = m_rests && !m_comes_down && m_rested > m_looks_for_perch;
    if (!idles || m_perch_range <= 0.f || body.memory().enemy().selected() || body.is_base_monster_with_enemy())
        return;
    if (m_flight.perch(body.Position(), m_perch_range))
    {
        m_stop.reset();
        m_looks_for_perch = flt_max;
    }
    else
        m_looks_for_perch = m_rested + g_fly->perch_delay;
}

Fvector FlyDrive::follow(const float dt)
{
    if (dt >= EPS)
    {
        if (hangs())
            m_flight.body.state().heading = -body.movement().m_body.current.yaw;
        m_end.reset();
        if (m_flight.attacks())
        {
            m_comes_down = false;
            m_rests = false;
        }
        else if (!m_comes_down)
            lead(dt);
        m_flight.move(dt);
        sound();
    }
    body.movement().set_speed(m_flight.speed());
    return m_flight.pose().position;
}

void FlyDrive::lead(const float dt)
{
    CMovementManager& way = body.movement();
    if (!way.goes_along_path())
    {
        m_rested += dt;
        if (m_rested > g_fly->way_lost_for)
            rest();
        return;
    }
    m_rests = false;
    m_rested = 0.f;

    CDetailPathManager& line = way.detail();
    const Nav::FlightModel& model = m_flight.body.model;
    const Fvector& end = line.path().back().position;
    const float left = m_flight.body.now().position.distance_to_xz(end);
    if (left <= std::max(g_fly->comes_to_end, can_hang() ? 0.f : model.turn_radius(model.slowest)))
    {
        const u32 passed = line.passed_point();
        line.passed_point() = u32(line.path().size()) - 1;
        way.on_travel_point_change(passed);
        return;
    }

    const bool high = left > g_fly->flies_high_from * (m_height - m_low);
    const float pace = way.old_desirable_speed();
    // High over its end there may be no room where there is a way to the end itself.
    if (!high)
        m_end = line.path().back().vertex_id;
    m_flight.go_to({
        .place = {end.x, end.y + (high ? m_height : m_low), end.z},
        .end_speed = high || line.state_patrol_path() ? pace : 0.f,
        .pace = pace,
    });
}

// Down to its low height as it stops, or round there; then it hangs or sits.
void FlyDrive::rest()
{
    const Nav::FlightState& now = m_flight.body.now();
    if (!m_rests)
    {
        m_rests = true;
        m_looks_for_perch = g_fly->perch_delay;
        if (!m_flight.sits())
        {
            const float height = ground(now.position).y + m_low;
            const float stops = _sqr(now.speed) / (2.f * m_flight.body.model.brake) + _abs(now.position.y - height);
            Fvector place = Fvector().mad(now.position, Fvector().setHP(now.heading, 0.f), stops);
            place.y = height;
            m_flight.hold(place);
            if (can_hang())
                m_stop = place;
        }
    }
    else if (m_stop && now.speed < g_fly->hangs_under && now.position.distance_to(*m_stop) < g_fly->hangs_within)
    {
        m_stop.reset();
        m_flight.rest();
    }
}

void FlyDrive::come_down(const bool down)
{
    if (m_comes_down == down)
        return;
    m_comes_down = down;
    m_rests = false;
    if (!down || m_flight.sits())
        return;

    const Fvector& here = m_flight.body.now().position;
    const xr_vector<Nav::PathPoint>& line = body.movement().path();
    const bool ends_here = !line.empty() && here.distance_to_xz(line.back().position) < g_fly->seat_within * m_height;
    const Fvector seat = ends_here ? line.back().position : ground(here);
    m_flight.land_at(seat, {seat.x, seat.y + std::max(m_low, body.Radius()), seat.z});
}

void FlyDrive::sound()
{
    m_numbers.tell(m_sound, m_flight);
    const bool sounds = !m_flight.sits();
    if (sounds == m_sounds)
        return;
    m_sounds = sounds;
    if (sounds)
    {
        m_sound.start(&body, body.Position());
        carry_sound(m_sound, body);
    }
    else
        m_sound.stop(true);
}

Fmatrix FlyDrive::looking(const float yaw, const float pitch) const
{
    // The slower it goes, the more it is held by its wings alone, and level.
    const Fvector hpb = m_flight.pose().hpb;
    const float share = std::min(m_flight.speed() / g_fly->leans_at, 1.f);
    Fmatrix axes;
    axes.setHPB(-yaw, hpb.y * share - pitch, hpb.z * share);
    return axes;
}

void FlyDrive::stand(const Fvector& place, const float yaw, const float pitch)
{
    body.XFORM() = looking(yaw, pitch);
    body.Position() = place;
}

std::optional<float> FlyDrive::yaw() const
{
    if (hangs())
        return {};
    return -m_flight.pose().hpb.x;
}

BodyFrame FlyDrive::frame() const
{
    BodyFrame frame = GroundDrive::frame();
    if (m_flight.sits())
        frame.support = SupportKind::Ground;
    else
    {
        frame.velocity = m_flight.body.now().velocity();
        frame.support = SupportKind::Air;
    }
    return frame;
}
