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

namespace
{
constexpr float comes_to_end = .75f; // m
constexpr float gap_of_ways = .3f; // s, without a way: another one may be on its way to it
constexpr float perch_delay = 3.f; // s
} // namespace

void FlyDrive::load(pcstr section)
{
    const auto number = [section](pcstr key, const float usual) {
        return pSettings->read_if_exists<float>(section, key, usual);
    };
    const float thrust = std::max(number("fly_thrust", 8.f), 1.f);
    m_flight.body.model = {
        .fastest = std::max(number("fly_speed", 10.f), 1.f),
        .slowest = std::max(number("fly_slowest_speed", 0.f), 0.f),
        .thrust = thrust,
        .brake = thrust,
        .weight = .5f * thrust,
        .upkeep = .2f,
        .turn = {.still = std::max(number("fly_turn", 2.5f), .1f)},
        .lift = 2.f * Nav::FlightModel::gravity,
        .steepest_bank = 1.f,
        .turn_time = .15f,
        .climb = {.still = 1.5f},
        .steepest = .9f,
    };
    Nav::FlightModel& model = m_flight.body.model;
    model.slowest = std::min(model.slowest, .9f * model.fastest);
    model.dive_speed = 1.5f * model.fastest;

    m_low = std::max(number("fly_low_height", 1.2f), 0.f);
    m_height = std::max(number("fly_height", 6.f), m_low);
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
    m_flight.begin({body.Radius(), body.Radius() / 2.f}, flies);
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
        m_looks_for_perch = m_rested + perch_delay;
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
        if (m_rested > gap_of_ways)
            rest();
        return;
    }
    m_rests = false;
    m_rested = 0.f;

    CDetailPathManager& line = way.detail();
    const Nav::FlightModel& model = m_flight.body.model;
    const Fvector& end = line.path().back().position;
    const float left = m_flight.body.now().position.distance_to_xz(end);
    if (left <= std::max(comes_to_end, can_hang() ? 0.f : model.turn_radius(model.slowest)))
    {
        const u32 passed = line.passed_point();
        line.passed_point() = u32(line.path().size()) - 1;
        way.on_travel_point_change(passed);
        return;
    }

    const bool high = left > 2.f * (m_height - m_low);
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
        m_looks_for_perch = perch_delay;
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
    else if (m_stop && now.speed < .5f && now.position.distance_to(*m_stop) < .5f)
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
    const bool ends_here = !line.empty() && here.distance_to_xz(line.back().position) < 2.f * m_height;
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
    constexpr float leans_at = 2.f; // m/s
    const Fvector hpb = m_flight.pose().hpb;
    const float share = std::min(m_flight.speed() / leans_at, 1.f);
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
