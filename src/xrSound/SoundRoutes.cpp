// Copyright (c) 2026 Grizzly
// Released under the MIT licence, see License.txt

#include "stdafx.h"

#include "SoundGeometry.h"
#include "SoundRoutes.h"

#include <array>
#include <numbers>
#include <tuple>

namespace
{
constexpr u32 MOST_POINTS = 256;
constexpr float FARTHEST_WAY = 80.f; // metres
constexpr float LONGEST_STEP = 12.f, SHORTEST_STEP = 1.f;
constexpr float OFF_THE_WALL = .4f;
constexpr float SPACING = 1.2f, SPACING_GROWS = .06f; // metres between points; the farther, the thinner they are
constexpr float LEVEL_RISE = .3f, STEEP_RISE = .9f; // rooms lie beside each other more than over
constexpr u32 STEEP_ONE_IN = 4;

// Tries in an update at most, and in a second.
constexpr u32 GROWS = 6, GROWS_OF_A_CHANGE = 32, CHECKS = 8, CHECKS_OF_A_CHANGE = 48;
constexpr float UPDATES_A_SECOND = 62.5f;
constexpr float QUIET_AFTER = 3.f, QUIET_SHARE = .25f; // seconds after which so much of them is enough
constexpr u32 UNKNOWN = 1200; // tries to go on after a change: of three rooms in a row they find the last one
constexpr u32 CANDIDATES = 6;
constexpr float METRES_A_TRY = 6.f;
constexpr u32 PARENTS = 3; // the points with a shorter way that a new one may hang on, beside the one it was seen from

constexpr float STEP = 1.f; // metres the listener goes between two places he is known at
constexpr float JUMP = 4.f; // he was put there: nothing is known

constexpr u32 BY_THE_SOURCE = 5, SHORTEST_WAYS = 3; // the points a sound is looked for from
constexpr u32 MOST_BENDS = 8;
constexpr float FURTHER_BENDS = .3f; // of what they take beside the sharpest: the rooms between carry a sound on

// The few least of many.
template <u32 COUNT>
struct Least
{
    std::array<std::pair<float, u32>, COUNT> found;
    u32 count{};

    void offer(float value, u32 index)
    {
        if (count == COUNT && value >= found[COUNT - 1].first)
            return;
        u32 at = count < COUNT ? count++ : COUNT - 1;
        for (; at && found[at - 1].first > value; --at)
            found[at] = found[at - 1];
        found[at] = { value, index };
    }
};
} // namespace

void SoundRoutes::update(const SoundGeometry& geometry, const Fvector& listener, float dt)
{
    m_rays = 0;
    m_quiet += dt;
    if (!geometry)
    {
        m_points.clear();
        return;
    }
    if (m_points.empty() || m_points[ROOT].at.distance_to(listener) > JUMP)
    {
        m_points.clear();
        m_points.push_back({ .at = listener });
        m_checked = m_to_check = 0;
        m_to_grow = UNKNOWN;
        m_quiet = 0.f;
    }
    if (m_points[ROOT].at.distance_to(listener) > STEP)
    {
        // All hangs on where he was until check() sees it from where he is.
        const u32 left = u32(m_points.size());
        for (Point& point : m_points)
            if (point.before == ROOT)
                point.before = left;
        m_points.push_back({ .at = m_points[ROOT].at, .before = ROOT, .left_behind = true });
        m_points[ROOT] = { .at = listener };
        m_quiet = 0.f;
    }

    if (const u32 state = geometry.state(); std::exchange(m_state, state) != state)
    {
        m_to_check = u32(m_points.size());
        m_to_grow = UNKNOWN;
        m_quiet = 0.f;
    }
    const auto take = [dt, share = m_quiet > QUIET_AFTER ? QUIET_SHARE : 1.f](SoundPace& pace, u32 most) {
        return pace.take(dt * share, UPDATES_A_SECOND * float(most), most);
    };
    const u32 checks = take(m_checking, m_to_check ? CHECKS_OF_A_CHANGE : CHECKS);
    const u32 grows = take(m_growing, m_to_grow ? GROWS_OF_A_CHANGE : GROWS);
    m_to_check -= std::min(m_to_check, checks);
    m_to_grow -= std::min(m_to_grow, grows);
    check(geometry, checks);
    finish();
    for (u32 i = 0; i < grows; ++i)
        grow(geometry);
    finish();
}

// Whether what a point hangs on is still in sight, or even what that one hangs on.
void SoundRoutes::check(const SoundGeometry& geometry, u32 count)
{
    for (count = std::min(count, u32(m_points.size()) - 1); count; --count)
    {
        m_checked = m_checked + 1 < m_points.size() ? m_checked + 1 : 1;
        Point& point = m_points[m_checked];
        const Point& before = m_points[point.before];
        ++m_rays;
        if (point.before != ROOT)
        {
            if (geometry.clear(m_points[before.before].at, point.at))
            {
                point.before = before.before;
                continue;
            }
            ++m_rays;
        }
        point.gone = !geometry.clear(before.at, point.at);
    }
}

void SoundRoutes::grow(const SoundGeometry& geometry)
{
    // From one of them to somewhere in sight: of a few the one least was tried from, sooner a near one.
    u32 before = ROOT;
    float least = flt_max;
    for (u32 i = 0; i < CANDIDATES; ++i)
    {
        const u32 any = m_random.next() % u32(m_points.size());
        const float tired = float(m_points[any].tries) + m_points[any].length / METRES_A_TRY;
        if (tired < least)
        {
            least = tired;
            before = any;
        }
    }
    ++m_points[before].tries;
    const Fvector from = m_points[before].at;
    const float angle = m_random.unit() * 2.f * std::numbers::pi_v<float>;
    const float rise = (m_random.unit() * 2.f - 1.f) * (m_random.next() % STEEP_ONE_IN ? LEVEL_RISE : STEEP_RISE);
    const float level = std::sqrt(1.f - rise * rise);
    const Fvector way{ std::cos(angle) * level, rise, std::sin(angle) * level };
    SoundGeometry::Hit hit;
    ++m_rays;
    const float free = geometry.nearest(from, way, LONGEST_STEP, hit) ? hit.range - OFF_THE_WALL : LONGEST_STEP;
    if (free < SHORTEST_STEP)
        return;
    const float reach = SHORTEST_STEP + (free - SHORTEST_STEP) * std::sqrt(m_random.unit());
    const Fvector at = Fvector(from).mad(way, reach);

    // Beside one there is already another tells nothing.
    float length = m_points[before].length + reach;
    Least<PARENTS> shorter;
    for (u32 i = 0; i < m_points.size(); ++i)
    {
        const Point& point = m_points[i];
        const float distance = point.at.distance_to(at);
        if (distance < SPACING + SPACING_GROWS * point.length)
            return;
        if (i != before && distance < LONGEST_STEP && point.length + distance < length)
            shorter.offer(point.length + distance, i);
    }
    for (u32 i = 0; i < shorter.count; ++i)
    {
        ++m_rays;
        if (geometry.clear(m_points[shorter.found[i].second].at, at))
        {
            std::tie(length, before) = shorter.found[i];
            break;
        }
    }
    if (length <= FARTHEST_WAY)
        m_points.push_back({ .at = at, .length = length, .before = before });
}

// After all it hangs on.
void SoundRoutes::measure(u32 index)
{
    if (std::exchange(m_order[index], index) == index)
        return;
    Point& point = m_points[index];
    measure(point.before);
    Point& before = m_points[point.before];
    point.length = before.length + point.at.distance_to(before.at);
    point.bends = before.bends + 1;
    point.leaf = true;
    before.leaf = false;
    point.gone = point.gone || before.gone;
}

// Measures the tree anew and takes away what is gone, all that hung on it, and the farthest when there are too many.
void SoundRoutes::finish()
{
    const u32 count = u32(m_points.size());
    m_order.assign(count, count);
    m_order[ROOT] = ROOT;
    for (u32 i = 0; i < count; ++i)
        measure(i);
    u32 alive = 0;
    for (Point& point : m_points)
    {
        point.gone = point.gone || (point.left_behind && point.leaf);
        alive += !point.gone;
    }
    for (; alive > MOST_POINTS; --alive)
    {
        u32 farthest = ROOT;
        for (u32 i = 0; i < count; ++i)
            if (const Point& point = m_points[i];
                point.leaf && !point.gone && point.length > m_points[farthest].length)
                farthest = i;
        if (farthest == ROOT)
            break;
        m_points[farthest].gone = true;
    }

    u32 kept = 0;
    for (u32 i = 0; i < count; ++i)
        if (!m_points[i].gone)
        {
            m_order[i] = kept;
            m_points[kept++] = m_points[i];
        }
    if (kept == count)
        return;
    m_points.resize(kept);
    for (Point& point : m_points)
        point.before = m_order[point.before];
    m_checked = std::min(m_checked, kept - 1);
}

SoundRoutes::Way SoundRoutes::find(
    const SoundGeometry& geometry, const Fvector& listener, const Fvector& source) const
{
    if (m_points.empty())
        return {};
    // What is by the source sees it most likely; of what has the shortest ways something may.
    Least<BY_THE_SOURCE> close;
    Least<SHORTEST_WAYS> direct;
    for (u32 i = 0; i < m_points.size(); ++i)
    {
        const float distance = m_points[i].at.distance_to(source);
        close.offer(distance, i);
        direct.offer(distance + m_points[i].length, i);
    }
    u32 best = u32(m_points.size());
    float shortest = flt_max;
    const auto try_from = [&](const auto& points) {
        for (u32 i = 0; i < points.count; ++i)
        {
            const u32 index = points.found[i].second;
            const Point& point = m_points[index];
            const float length = point.length + point.at.distance_to(source);
            if (length < shortest && point.bends <= MOST_BENDS && geometry.clear(point.at, source))
            {
                shortest = length;
                best = index;
            }
        }
    };
    try_from(close);
    try_from(direct);
    if (best == m_points.size())
        return {};

    // From the source to the listener, without the corners that need not be and the others drawn in.
    std::array<Fvector, MOST_BENDS + 3> way;
    u32 count = 0;
    way[count++] = source;
    for (; best != ROOT; best = m_points[best].before)
        way[count++] = m_points[best].at;
    way[count++] = m_points[ROOT].at;
    way[count++] = listener;
    for (u32 i = 1; i + 1 < count;)
        if (geometry.clear(way[i - 1], way[i + 1]))
            std::copy(way.begin() + i + 1, way.begin() + count--, way.begin() + i);
        else
            ++i;
    for (u32 i = 1; i + 1 < count; ++i)
    {
        const Fvector drawn = Fvector().lerp(way[i], nearest_between(way[i - 1], way[i + 1], way[i]), .5f);
        if (geometry.clear(way[i - 1], drawn) && geometry.clear(drawn, way[i + 1]))
            way[i] = drawn;
    }

    Way found{ .corner = way[count - 2], .found = true };
    SoundBands sharpest, all;
    for (u32 i = 1; i < count; ++i)
        found.length += way[i - 1].distance_to(way[i]);
    for (u32 i = 1; i + 1 < count; ++i)
    {
        const SoundBands loss = bend_loss(way[i - 1], way[i], way[i + 1]);
        all += loss;
        sharpest = SoundBands::each([](float a, float b) { return std::max(a, b); }, sharpest, loss);
    }
    found.loss = all * FURTHER_BENDS + sharpest * (1.f - FURTHER_BENDS);
    return found;
}
