// Copyright (c) 2026 Grizzly
// Released under the MIT licence, see License.txt

#include "stdafx.h"

#include "SoundGeometry.h"
#include "SoundPath.h"
#include "SoundRoutes.h"

#include "xrCore/Tuning.h"

#include <numbers>

namespace
{
// configs\engine\sound_ways.ltx
struct SoundPathData
{
    u32 tries, first_tries;
    float settling, lifted, small, points_within, remembered;
    int first_points, first_draws;
    Fvector2 aside;
    float clearance, shorter, past_the_corner, level_share, level_tilt, easy, highest;
    xr_vector<float> wider;

    void Read(const Tuning::Section& in)
    {
        in(tries, "tries");
        in(first_tries, "first_tries");
        in(settling, "settling", .001f);
        in(lifted, "lifted");
        in(small, "small");
        in(first_points, "first_points", 0);
        in(points_within, "points_within");
        in(remembered, "remembered", 0.f, 1.f);
        in(aside, "aside", .01f, 1000.f);
        in(clearance, "clearance");
        in(shorter, "shorter");
        in(wider, "wider");
        in(first_draws, "first_draws", 0);
        in(past_the_corner, "past_the_corner", 0.f);
        in(level_share, "level_share");
        in(level_tilt, "level_tilt");
        in(easy, "easy");
        in(highest, "highest");
    }
};
const Tuning::Table<SoundPathData> g_sound_path{"engine_sound_path"};

// The height of a place in the open air along the way that has something over it.
constexpr float COVERED = -1.f;

// Of the whole way at least what its whole detour takes, however short the piece between its two bends is.
SoundBands bends_loss(const Fvector& from, const Fvector& near_corner, const Fvector& far_corner, const Fvector& to)
{
    const float detour = from.distance_to(near_corner) + near_corner.distance_to(far_corner) +
        far_corner.distance_to(to) - from.distance_to(to);
    return SoundBands::each([](float a, float b) { return std::max(a, b); }, bend_loss(detour),
        bend_loss(from, near_corner, far_corner) + bend_loss(near_corner, far_corner, to));
}

SoundBands energy_of(const SoundBands& loss)
{
    return { decibels_to_energy(-loss.low), decibels_to_energy(-loss.mid), decibels_to_energy(-loss.high) };
}

SoundBands loss_of(const SoundBands& energy)
{
    const float silence = g_sound_air->silence;
    return SoundBands::each([](float e, float least) { return std::max(-10.f * std::log10(std::max(e, least)), 0.f); },
        energy, { silence, silence, silence });
}

Fvector lifted(const Fvector& source, const Fvector& line, float distance)
{
    return Fvector(source).mad(line, -std::min(g_sound_path->lifted, distance * .5f));
}
} // namespace

u32 SoundPath::usual_tries() { return g_sound_path->tries; }
u32 SoundPath::first_tries() { return g_sound_path->first_tries; }

void SoundPath::glance(const SoundGeometry& geometry, const Ends& ends)
{
    Fvector line;
    line.sub(ends.source, ends.listener);
    const float distance = line.magnitude();
    m_loss = {};
    if (distance > EPS_L && geometry)
        m_loss = geometry.cross(ends.listener, lifted(ends.source, line.div(distance), distance)).loss;
    m_aim = m_loss;
    m_turn.set(0.f, 0.f, 0.f);
    m_turn_aim = m_turn;
    m_followed = true;
}

void SoundPath::look(const SoundGeometry& geometry, const SoundRoutes* routes, const Ends& ends, u32 tries)
{
    const SoundPathData& path = *g_sound_path;
    const bool first = !std::exchange(m_looked, true);
    look_into_the_wind(geometry, ends, first);
    Ends to = ends;
    Fvector line;
    line.sub(ends.source, ends.listener);
    const float distance = line.magnitude();
    // A sound at the listener's own ears has nothing in between.
    if (distance <= EPS_L || !geometry)
    {
        m_aim = {};
        m_turn_aim.set(0.f, 0.f, 0.f);
        m_through = { 1.f, 1.f, 1.f };
        m_straight = 2.f;
        m_round.found = false;
        m_rooms = {};
        return;
    }
    line.div(distance);
    to.source = lifted(ends.source, line, distance);

    // Straight on: to the middle of the source and, of a large one, to points all over it.
    const SoundGeometry::Crossing middle = geometry.cross(to.listener, to.source);
    SoundBands through = energy_of(middle.loss), straight = energy_of(middle.whole);
    if (ends.size > path.small)
    {
        Fvector right, up;
        Fvector::generate_orthonormal_basis(line, up, right);
        const int points = first ? path.first_points : 1;
        for (int i = 0; i < points; ++i)
        {
            const float angle = m_random.unit() * 2.f * std::numbers::pi_v<float>;
            Fvector aside{};
            aside.mad(right, std::cos(angle)).mad(up, std::sin(angle));
            float reach = ends.size * std::sqrt(m_random.unit());
            // Of the source, not of the ground it stands on.
            if (SoundGeometry::Hit hit; geometry.nearest(to.source, aside, reach, hit))
                reach = hit.range * path.points_within;
            const SoundGeometry::Crossing beside = geometry.cross(to.listener, Fvector(to.source).mad(aside, reach));
            through += energy_of(beside.loss);
            straight += energy_of(beside.whole);
        }
        through = through * (1.f / float(points + 1));
        straight = straight * (1.f / float(points + 1));
    }
    const float keep = first ? 0.f : path.remembered;
    m_through = m_through * keep + through * (1.f - keep);
    m_straight = m_straight * keep + (straight.low + straight.mid) * (1.f - keep);

    // Round it.
    if (middle.blocked)
        look_round(geometry, to, middle.first, middle.last, tries);
    else
        m_round.found = false;

    // By the ways it may come: the better of the two, they may be one.
    const auto carries = [distance](const SoundBands& loss, float length) {
        return energy_of(loss) * _sqr(distance / std::max(length, distance));
    };
    SoundBands round, rooms;
    Fvector corner = m_round.near_corner;
    if (m_round.found)
        round = carries(bends_loss(to.listener, m_round.near_corner, m_round.far_corner, to.source), m_round.length);
    if (middle.blocked && routes && round.mid < decibels_to_energy(-path.easy))
    {
        if (const SoundRoutes::Way way = routes->find(geometry, to.listener, to.source); way.found)
        {
            rooms = carries(way.loss, way.length);
            m_rooms_corner = way.corner;
        }
        m_rooms = m_rooms * keep + rooms * (1.f - keep);
        if (m_rooms.low + m_rooms.mid > round.low + round.mid)
        {
            round = m_rooms;
            corner = m_rooms_corner;
        }
    }
    else
        m_rooms = {};

    m_aim = loss_of(m_through + round);
    m_turn_aim.set(0.f, 0.f, 0.f);
    if (const float comes = round.low + round.mid; comes > g_sound_air->silence)
    {
        Fvector from;
        from.sub(corner, to.listener).normalize_safe();
        // It is heard to be where most of it really comes from: that walls are kept from silencing it moves nothing.
        m_turn_aim.sub(from, line).mul(comes / (comes + m_straight));
    }
}

// A way round is no other way for the wind: where it has a say, corners are near against the whole.
void SoundPath::look_into_the_wind(const SoundGeometry& geometry, const Ends& ends, bool first)
{
    const bool known = std::exchange(m_wind_known, ends.wind);
    if (!ends.wind || !geometry.has_sky())
    {
        m_wind_aim = {};
        return;
    }
    for (u32 asked = known && !first ? 1 : PLACES; asked; --asked)
    {
        const u32 place = m_next_place++ % PLACES;
        const Fvector at =
            Fvector().lerp(ends.listener, ends.source, (float(place) + .5f) / float(PLACES));
        float& height = m_heights[place];
        height = COVERED;
        if (!geometry.clear(at, Fvector(at).add(Fvector{ 0.f, g_sound_open_place->above, 0.f })))
            continue;
        SoundGeometry::Hit ground;
        const float highest = g_sound_path->highest;
        height = geometry.nearest(at, { 0.f, -1.f, 0.f }, highest, ground) ? ground.range : highest;
    }
    float open = 0.f, heights = 0.f;
    for (const float height : m_heights)
        if (height >= 0.f)
        {
            open += 1.f;
            heights += height;
        }
    m_wind_aim = { open / float(PLACES), heights / std::max(open, 1.f) };
}

void SoundPath::look_round(const SoundGeometry& geometry, const Ends& ends, float first, float last, u32 tries)
{
    const SoundPathData& path = *g_sound_path;
    const Fvector &from = ends.listener, &to = ends.source;
    Fvector line;
    line.sub(to, from);
    const float distance = line.magnitude();
    line.div(distance);

    const auto length_by = [&](const Fvector& near_corner, const Fvector& far_corner) {
        return from.distance_to(near_corner) + near_corner.distance_to(far_corner) + far_corner.distance_to(to);
    };
    const auto take = [&](const Fvector& near_corner, const Fvector& far_corner) {
        if (!geometry.clear(from, near_corner) || !geometry.clear(near_corner, far_corner) ||
            !geometry.clear(far_corner, to))
            return false;
        m_round = { near_corner, far_corner, length_by(near_corner, far_corner), true };
        return true;
    };

    // The same way from where the ends are now.
    if (std::exchange(m_round.found, false))
    {
        const auto aside = [&](const Fvector& corner, float wider) {
            Fvector offset;
            offset.sub(corner, from);
            offset.mad(line, -offset.dotproduct(line));
            return Fvector(corner).mad(offset, wider - 1.f);
        };
        const Fvector near_corner = m_round.near_corner, far_corner = m_round.far_corner;
        for (const float wider : path.wider)
            if (take(aside(near_corner, wider), aside(far_corner, wider)))
                break;
    }

    // Beside what blocks the straight line: across the line, and along the wall - there its doors, windows and ends are.
    struct Side
    {
        Fvector before, behind, right, up;

        Side(const Fvector& before, const Fvector& behind, const Fvector& across)
            : before(before), behind(behind), up{ 0.f, 1.f, 0.f }
        {
            if (std::abs(across.y) > .95f)
                up.set(1.f, 0.f, 0.f);
            right.crossproduct(up, across).normalize();
            up.crossproduct(across, right);
        }
    };
    const Fvector in = Fvector(from).mad(line, std::max(first - path.clearance, first * .5f));
    const Fvector out = Fvector(from).mad(line, std::min(last + path.clearance, .5f * (last + distance)));
    Side sides[2]{ { in, out, line }, { in, out, line } };
    if (SoundGeometry::Hit wall; geometry.nearest(from, line, first + path.clearance, wall))
        sides[1] = { Fvector(from).mad(line, first).mad(wall.normal, path.clearance),
            Fvector(from).mad(line, last).mad(wall.normal, -path.clearance), wall.normal };

    const bool many = tries > path.tries;
    for (u32 i = 0; i < tries; ++i)
    {
        // Of many the nearer ones first.
        const float share = many ? (float(i) + m_random.unit()) / float(tries) : m_random.unit();
        const float reach = path.aside.x * std::pow(path.aside.y / path.aside.x, share);
        float angle = m_random.unit() * 2.f * std::numbers::pi_v<float>;
        if (m_random.unit() < path.level_share)
            angle = std::sin(angle) * path.level_tilt + (std::cos(angle) < 0.f ? std::numbers::pi_v<float> : 0.f);
        const Side& side = sides[i & 1];
        const Fvector offset =
            Fvector(side.right).mul(std::cos(angle) * reach).mad(side.up, std::sin(angle) * reach);
        const Fvector near_corner = Fvector(side.before).add(offset), far_corner = Fvector(side.behind).add(offset);
        if (!m_round.found || length_by(near_corner, far_corner) < m_round.length * path.shorter)
            take(near_corner, far_corner);
    }

    for (int draws = many ? path.first_draws : 1; draws && m_round.found; --draws)
        draw_tighter(geometry, ends);
}

// What is drawn tight lies against the edges it goes round, as sound does.
void SoundPath::draw_tighter(const SoundGeometry& geometry, const Ends& ends)
{
    Fvector &near_corner = m_round.near_corner, &far_corner = m_round.far_corner;
    const auto between = [](const Fvector& a, const Fvector& b, float t) { return Fvector().lerp(a, b, t); };

    // From somewhere on its first piece straight to somewhere on its last; now and then without the corner at all.
    const auto somewhere = [this, past = g_sound_path->past_the_corner] {
        return std::max(m_random.unit() * (1.f + past) - past, 0.f);
    };
    const float in = somewhere(), out = somewhere();
    const Fvector from = between(ends.listener, near_corner, in), to = between(ends.source, far_corner, out);
    if ((in > 0.f || out > 0.f) && geometry.clear(from, to))
    {
        near_corner = in > 0.f ? from : between(ends.listener, to, .5f);
        far_corner = out > 0.f ? to : between(near_corner, ends.source, .5f);
    }

    // Each corner towards the straight line between what it lies between.
    const auto nearer = [&](const Fvector& before, Fvector& corner, const Fvector& after) {
        const Fvector drawn = between(corner, nearest_between(before, after, corner), .5f);
        if (geometry.clear(before, drawn) && geometry.clear(drawn, after))
            corner = drawn;
    };
    nearer(ends.listener, near_corner, far_corner);
    nearer(near_corner, far_corner, ends.source);
    m_round.length = ends.listener.distance_to(near_corner) + near_corner.distance_to(far_corner) +
        far_corner.distance_to(ends.source);
}

void SoundPath::follow(float dt)
{
    const float share = std::exchange(m_followed, true) ? 1.f - std::exp(-dt / g_sound_path->settling) : 1.f;
    m_loss += (m_aim + m_loss * -1.f) * share;
    m_turn.lerp(Fvector(m_turn), m_turn_aim, share);
    m_wind.share += (m_wind_aim.share - m_wind.share) * share;
    m_wind.height += (m_wind_aim.height - m_wind.height) * share;
}

Fvector SoundPath::direction(const Fvector& straight) const
{
    const Fvector turned = Fvector(straight).add(m_turn);
    const float length = turned.magnitude();
    return length > EPS_L ? Fvector(turned).div(length) : straight;
}
