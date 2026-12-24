// Copyright (c) 2026 Grizzly
// Released under the MIT licence, see License.txt
#include "StdAfx.h"

#include "drive_route.h"

#include "ai/perception/transparency.h"
#include "frame_systems.h"
#include "GameObject.h"
#include "Level.h"
#include "level_roads.h"
#include "restricted_object.h"

#include <algorithm>

namespace
{
constexpr Nav::Patience NoRoadRests{.failures = 1, .rest = 5000, .of_the_question = true};
constexpr u32 LookAgainForRoad = 2000; // ms
constexpr u32 WaitsForOthers = 3000;
constexpr u32 PushesFor = 4000; // what does not let it go

constexpr float SameGoal = 1.f; // metres
constexpr float OffLine = 1.f;
constexpr float NextSectionAt = 25.f; // from the end of the line
constexpr float SeesStanding = 80.f;
constexpr float SeesOver = 6.f; // and under the place it is at
constexpr float StandsStill = .2f; // metres a second
// The search looks at each of them wherever it looks for room.
constexpr size_t MostStanding = 48;
// Stuck so many times about one place it goes there no more.
constexpr u32 MostStuck = 4;
constexpr float GotOn = 15.f; // metres from there
constexpr size_t MostUnseen = 8;

// Leaves, glass and wire hide as much of the ground as their materials say.
bool sees_ground(const Fvector& eyes, const Fvector& place)
{
    constexpr float least = .3f;
    Fvector way = Fvector(place).sub(eyes);
    const float range = way.magnitude();
    if (range < EPS_L)
        return true;
    const auto dims = [](collide::rq_result& met, void* const clear) {
        float& left = *static_cast<float*>(clear);
        left *= Perception::transparency(met.O, met.element);
        return left > least;
    };
    static collide::rq_results met;
    float clear = 1.f;
    Level().ObjectSpace.RayQuery(
        met, collide::ray_defs(eyes, way.div(range), range, CDB::OPT_CULL, collide::rqtStatic), dims, &clear, nullptr, nullptr);
    return clear > least;
}
} // namespace

CDriveRoute::CDriveRoute(const CGameObject& body, const CRestrictedObject* restrictions, const Nav::Vehicle& vehicle)
    : Agent(GameFrame::paths, NoRoadRests), m_body(body), m_restrictions(restrictions), m_vehicle(vehicle),
      m_balls(balls_of(vehicle)), m_pursuit(LookAgainForRoad)
{
}

void CDriveRoute::go(const CGameObject& driver, const Place& place, const std::span<const Goal> goals)
{
    using enum Nav::Pursuit::Look;
    const u32 now = Device.dwTimeGlobal;
    const Fvector& goal = goals[m_first && goals.size() > 1 ? 1 : 0].position;
    const Nav::Pursuit::Look look = m_pursuit.look(*this, place.position, goal, SameGoal, now,
        [this] { return holds() && !waits_too_long() && !is_stuck(); });
    if (look == Waits)
        return;
    if (look != Holds)
        m_asks = Asks::Way;
    else if (left_on_line() > NextSectionAt)
        return;
    else if (!m_whole)
        m_asks = Asks::Section;
    else if (goals.size() > 1 && !m_first && !m_no_leg)
        m_asks = Asks::Leg;
    else
        return;

    m_space = &LevelRoads::of(m_vehicle.body);
    switch (m_asks)
    {
    case Asks::Way:
        if (look == Anew)
        {
            m_unseen.clear();
            m_stuck_times = 0;
        }
        else if (is_stuck())
        {
            if (m_unseen.size() == MostUnseen)
                m_unseen.erase(m_unseen.begin());
            m_unseen.push_back(m_stuck_by);
            ++m_stuck_times;
        }
        m_stuck_since.reset();
        if (m_stuck_times >= MostStuck)
        {
            m_line.clear();
            m_point = m_seen = 0;
            m_first.reset();
            m_nowhere = true;
            return;
        }
        m_first.reset();
        m_pursuit.asks(goals.front().position, now);
        m_from = place;
        m_ahead_there = goals.front().ahead;
        m_is_there = m_no_leg = false;
        m_waits_since.reset();
        see_standing(place.position);
        break;
    case Asks::Section:
        m_pursuit.asks(m_pursuit.goal(), now);
        m_from.position = m_line.back().place();
        break;
    case Asks::Leg:
    {
        const Nav::RoadPoint& end = m_line.back();
        m_first = {.point = u32(m_line.size()) - 1, .goal = m_pursuit.goal()};
        m_pursuit.asks(goals[1].position, now);
        m_from = {.position = end.place(), .ahead = {end.pose.ahead_x(), 0.f, end.pose.ahead_z()}};
        m_ahead_there = goals[1].ahead;
        m_whole = false;
        see_standing(m_from.position);
        break;
    }
    }
    ask(&driver, now);
}

bool CDriveRoute::take_passed()
{
    if (!m_first || m_point < m_first->point)
        return false;
    m_first.reset();
    return true;
}

void CDriveRoute::see_standing(const Fvector& place)
{
    Fbox around;
    around.set(place, place);
    bodies_in(around.grow({SeesStanding, SeesOver, SeesStanding}), m_body, m_vehicle.body.step, m_others);
    m_standing = m_unseen;
    for (const Nav::Traveller& other : m_others)
        if (other.velocity.square_magnitude() < _sqr(StandsStill))
            m_standing.push_back({other.position, other.radius});
    if (m_standing.size() <= MostStanding)
        return;
    std::ranges::nth_element(m_standing, m_standing.begin() + MostStanding, {},
        [&](const Nav::RoadObstacle& standing) { return standing.place.distance_to_sqr(place); });
    m_standing.resize(MostStanding);
}

void CDriveRoute::stop()
{
    give_up();
    m_pursuit.ends();
    m_line.clear();
    m_point = m_seen = 0;
    m_aside = 0.f;
    m_nowhere = m_is_there = m_whole = m_ends_here = m_no_leg = false;
    m_first.reset();
    m_among_others.leave();
    m_waits_since.reset();
    m_stuck_since.reset();
    m_stuck_times = 0;
    m_unseen.clear();
}

bool CDriveRoute::holds()
{
    const auto are_same = [this] {
        for (size_t i = m_point; i < m_line.size(); ++i)
        {
            const Fvector2 place{m_line[i].pose.x, m_line[i].pose.z};
            if (!m_space->is_same(Fbox2().set(place, place).grow(m_vehicle.length), m_since))
                return false;
        }
        return true;
    };
    return !m_line.empty() && !m_ends_here && std::abs(m_aside) < OffLine && (m_whole || size_t(m_point) + 1 < m_line.size()) &&
        Nav::still_holds(m_space->changes(), m_since, are_same);
}

bool CDriveRoute::waits_too_long() const { return m_waits_since && Device.dwTimeGlobal - *m_waits_since > WaitsForOthers; }

bool CDriveRoute::is_stuck() const { return m_stuck_since && Device.dwTimeGlobal - *m_stuck_since > PushesFor; }

void CDriveRoute::mind_stuck(const Place& place, const float speed, const float wanted)
{
    constexpr float size = .4f; // of what it may be
    if (wanted == 0.f || std::abs(speed) > StandsStill)
    {
        m_stuck_since.reset();
        if (m_stuck_times && place.position.distance_to(m_stuck_at) > GotOn)
            m_stuck_times = 0;
        return;
    }
    if (m_stuck_since)
        return;
    m_stuck_since = Device.dwTimeGlobal;
    m_stuck_at = place.position;
    const float end = wanted > 0.f ? m_vehicle.length - m_vehicle.behind + size : -m_vehicle.behind - size;
    m_stuck_by = {.place = Fvector().mad(place.position, place.ahead, end), .radius = size};
}

float CDriveRoute::left_on_line() const
{
    float left = 0.f;
    for (size_t i = size_t(m_point) + 1; i < m_line.size(); ++i)
        left += m_line[i].pose.distance_to(m_line[i - 1].pose);
    return left;
}

void CDriveRoute::appear(const Place& place, const float speed)
{
    svector<Nav::Traveller, 8> body;
    for (const float ball : m_balls.ahead)
        body.push_back({.position = Fvector().mad(place.position, place.ahead, ball),
            .velocity = Fvector().mul(place.ahead, speed), .radius = m_balls.radius, .yields = false});
    m_among_others.is_at({body.begin(), body.size()}, {0.f, 1.f, 0.f});
}

float CDriveRoute::pace_among_others(const Place& place, const float pace)
{
    constexpr float looks_ahead = 3.f, gap = .3f; // seconds, metres
    constexpr float least = 6.f; // metres it looks along its line at least
    if (m_line.empty())
        return pace;
    const float brakes = 2.f * m_vehicle.slows_down;
    const float sees = std::max(pace * looks_ahead, least);
    Fbox line;
    line.set(place.position, place.position);
    float seen = 0.f;
    for (size_t i = size_t(m_point) + 1; i < m_line.size() && seen < sees; ++i)
    {
        line.modify(m_line[i].place());
        seen += m_line[i].pose.distance_to(m_line[i - 1].pose);
    }
    line.grow(m_vehicle.length);
    bodies_in(Fbox(line).grow(sees), m_body, m_vehicle.body.step, m_others);
    // Those who do not come to the line meanwhile.
    std::erase_if(m_others, [&](const Nav::Traveller& other) {
        return !Fbox(line).grow(other.radius + other.velocity.magnitude() * looks_ahead).contains(other.position);
    });
    if (m_others.empty())
        return pace;

    // Whether it would come nearer to one of them than it is now, when both go on, and touch it.
    const auto meets = [&](const Nav::RoadPoint& point, const float time) {
        for (const float ball : m_balls.ahead)
        {
            const Fvector there{point.pose.x + ball * point.pose.ahead_x(), point.y, point.pose.z + ball * point.pose.ahead_z()};
            const Fvector here = Fvector().mad(place.position, place.ahead, ball);
            for (const Nav::Traveller& other : m_others)
            {
                const Fvector then = Fvector().mad(other.position, other.velocity, time);
                const float reach = m_balls.radius + other.radius + gap, apart = then.distance_to_xz(there);
                if (apart < reach && apart < here.distance_to_xz(other.position) && _abs(then.y - there.y) < m_vehicle.body.height)
                    return true;
            }
        }
        return false;
    };
    float gone = 0.f;
    for (size_t i = size_t(m_point) + 1; i < m_line.size() && gone < sees; ++i)
    {
        // Where it goes the other way it stands and looks again.
        if (i > size_t(m_point) + 1 && m_line[i].backwards != m_line[i - 1].backwards)
            break;
        const Nav::RoadPoint& point = m_line[i];
        gone += point.pose.distance_to(m_line[i - 1].pose);
        if (meets(point, std::min(gone / std::max(pace, 1.f), looks_ahead)))
        {
            const float allowed = std::sqrt(brakes * std::max(gone - 1.f, 0.f));
            return allowed < 1.f ? 0.f : std::min(pace, allowed);
        }
    }
    return pace;
}

float CDriveRoute::pace_by_sight(const Place& place, const Sight& sight, const float pace)
{
    constexpr float apart = 3.f; // metres from one place he looks at to the next
    constexpr float low = .6f; // over the ground: what lies lower stops no vehicle
    constexpr u32 most = 8; // looks in a frame
    // Backwards it goes slowly enough.
    if (size_t(m_point) + 1 >= m_line.size() || m_line[m_point + 1].backwards)
        return pace;

    const float nose = m_vehicle.length - m_vehicle.behind;
    m_seen = std::max(m_seen, m_point + 1);
    float seen = place.position.distance_to_xz(m_line[m_point + 1].place()) - nose;
    for (u32 i = m_point + 1; i < m_seen; ++i)
        seen += m_line[i].pose.distance_to(m_line[i + 1].pose);
    for (u32 looks = 0; looks < most && Nav::speed_within(m_vehicle, seen) < pace;)
    {
        u32 next = m_seen;
        float way = 0.f;
        while (way < apart && size_t(next) + 1 < m_line.size() && !m_line[next + 1].backwards)
        {
            ++next;
            way += m_line[next].pose.distance_to(m_line[next - 1].pose);
        }
        // It stands there, whatever comes after.
        if (next == m_seen)
            return pace;
        // The ground right before the vehicle is under his nose.
        if (seen + way > apart)
        {
            const Fvector there = m_line[next].place().add({0.f, low, 0.f});
            if (there.distance_to(sight.eyes) > sight.reach || !sees_ground(sight.eyes, there))
                break;
            ++looks;
        }
        m_seen = next;
        seen += way;
    }
    return std::min(pace, Nav::speed_within(m_vehicle, std::max(seen, apart)));
}

ControlIntent CDriveRoute::drive(
    const Place& place, const float speed, const float steer, const float fastest, const Sight& sight)
{
    appear(place, speed);
    const Nav::RoadPose at{place.position.x, place.position.z, Nav::heading_of(place.ahead)};
    Nav::Driving driving = Nav::drive_along(m_vehicle, m_line, m_point, at, speed, Nav::curvature_of(m_vehicle, steer));
    m_aside = driving.aside;
    m_is_there = driving.is_there && m_whole && !m_line.empty();

    float pace = std::min(std::abs(driving.speed), fastest);
    if (pace > 0.f)
        pace = pace_by_sight(place, sight, pace);
    const float allowed = pace > 0.f ? pace_among_others(place, pace) : 0.f;
    if (pace > 0.f && allowed == 0.f)
        m_waits_since = m_waits_since.value_or(Device.dwTimeGlobal);
    else if (pace > 0.f)
        m_waits_since.reset();
    driving.speed = driving.speed < 0.f ? -allowed : allowed;
    mind_stuck(place, speed, driving.speed);
    return Nav::pedals(m_vehicle, driving, speed);
}

Nav::Outcome CDriveRoute::solve(const bool begins)
{
    if (begins && m_asks == Asks::Section)
        m_search.go_further();
    else if (begins)
        m_search.begin(*m_space, m_floor, m_vehicle, m_from.position, Nav::heading_of(m_from.ahead), m_pursuit.goal(),
            m_ahead_there ? std::optional(Nav::heading_of(*m_ahead_there)) : std::nullopt, m_standing);

    // The border is this worker's, and the next slice may be another one's.
    const u32 from = m_restrictions ? m_floor.node_under(m_from.position) : Nav::Floor::None;
    if (from == Nav::Floor::None)
        return m_search.go_on();
    const u32 to = m_floor.node_under(m_pursuit.goal());
    m_restrictions->add_border(from, to != Nav::Floor::None ? to : from);
    const Nav::Outcome outcome = m_search.go_on();
    m_restrictions->remove_border();
    return outcome;
}

void CDriveRoute::answer(const Nav::Outcome outcome)
{
    const bool found = outcome == Nav::Outcome::Found, further = m_asks != Asks::Way;
    if (!found && m_asks == Asks::Leg && m_first)
    {
        // It stops at the first goal, and from there looks again.
        m_pursuit.asks(m_first->goal, Device.dwTimeGlobal);
        m_first.reset();
        m_whole = m_no_leg = true;
        return;
    }
    // The way to the end of the line is still there: from there it is looked for anew.
    m_ends_here = further && !found;
    if (m_ends_here)
        return;
    m_nowhere = !found;
    // What it has passed is behind it.
    const u32 passed = further ? m_point : u32(m_line.size());
    m_line.erase(m_line.begin(), m_line.begin() + passed);
    m_point = 0;
    m_seen = m_seen > passed ? m_seen - passed : 0;
    if (m_first)
        m_first->point -= std::min(m_first->point, passed);
    m_whole = found && m_search.is_whole();
    // When the ground has changed since, what was found before is of the old one: the way holds no longer.
    if (!further)
        m_since = m_search.since();
    if (!found)
        return;
    // A section begins with the point the one before it ends at, and so does the line to the next goal.
    const xr_vector<Nav::RoadPoint>& line = m_search.line();
    m_line.insert(m_line.end(), line.begin() + (further ? 1 : 0), line.end());
    Nav::set_speeds(m_vehicle, m_line);
}
