// Copyright (c) 2026 Grizzly
// Released under the MIT licence, see License.txt
#include "stdafx.h"

#include "Avoidance.h"

#include "xrCore/Tuning.h"
#include "xrCore/_vector3d_ext.h"

#include <algorithm>
#include <cmath>
#include <utility>

// Optimal reciprocal collision avoidance (van den Berg, Guy, Lin and Manocha 2011). Every other one leaves a half-space of
// the velocities open; what is looked for is the place in all of them nearest to the wanted velocity.
namespace Nav
{
namespace
{
constexpr float Slack = 1e-4f; // metres a second
constexpr float Parallel = 1e-3f;

// configs\engine\passing.ltx.
struct Yielding
{
    float parts_within, full_pace, slow, turn_gains;
    xr_vector<float> turns;

    void Read(const Tuning::Section& in)
    {
        in(parts_within, "parts_within", .01f);
        in(full_pace, "full_pace");
        in(slow, "slow");
        in(turns, "turns");
        in(turn_gains, "turn_gains");
    }
};
const Tuning::Table<Yielding> g_yielding{"engine_avoidance"};
} // namespace

Avoidance::Avoidance(const Traveller& self, const float horizon, const float fastest, const Fvector* up)
    : m_self(self), m_horizon(horizon), m_fastest(fastest)
{
    if (up)
        m_surface.sides[m_surface.count++] = {*up, 0.f};
}

Fvector Avoidance::along_surface(const Fvector& way) const
{
    return m_surface.count ? way - m_surface.sides[0].normal * way.dotproduct(m_surface.sides[0].normal) : way;
}

void Avoidance::mind(const Traveller& other)
{
    const Fvector between = along_surface(other.position - m_self.position);
    const Fvector relative = along_surface(m_self.velocity - other.velocity);
    const float reach = m_self.radius + other.radius, distance = between.square_magnitude();
    const bool touches = distance <= reach * reach;

    // The velocities by which they meet are a cone that begins with a ball. From where the relative velocity is the
    // nearest place out of it lies along `out`, on a ball of the cone that is `part` of the way between them.
    float part = 1.f / (touches ? g_yielding->parts_within : m_horizon);
    Fvector out = relative - between * part;
    const float along = out.dotproduct(between);
    if (!touches && (along >= 0.f || along * along <= reach * reach * out.square_magnitude()))
    {
        const float both = between.dotproduct(relative);
        const float rest = relative.square_magnitude() -
            Fvector().crossproduct(between, relative).square_magnitude() / (distance - reach * reach);
        part = (both + std::sqrt(std::max(both * both - distance * rest, 0.f))) / distance;
        out = relative - between * part;
    }
    const float length = out.magnitude();
    if (length > Slack)
        out.div(length);
    else
    {
        // Straight at each other: each goes to its right.
        out.crossproduct(m_surface.count ? m_surface.sides[0].normal : Fvector{0.f, 1.f, 0.f}, between);
        if (out.square_magnitude() < EPS)
            out.set(between.y < 0.f ? -1.f : 1.f, 0.f, 0.f);
        out.normalize();
    }

    const float change = (reach * part - length) * (other.yields ? .5f : 1.f);
    const Other limit{{out, m_self.velocity.dotproduct(out) + change}, distance};
    if (m_others.size() < Most)
    {
        // In an order of chance few of the limits change what the ones before them have left; in the order the others stand
        // in, each of them may.
        m_others.push_back(limit);
        m_chance = m_chance * 1664525u + 1013904223u;
        std::swap(m_others[m_others.size() - 1], m_others[(m_chance >> 16) % m_others.size()]);
        return;
    }
    Other& farthest = *std::ranges::max_element(m_others, {}, &Other::distance);
    if (farthest.distance > distance)
        farthest = limit;
}

void Avoidance::hold_back(const Fvector& way, const float speed)
{
    if (m_walls.size() < MostWalls)
        m_walls.push_back({way * -1.f, -speed});
}

// Limits are taken one by one (Seidel 1991): where the nearest place so far is beyond the next one, the nearest place to
// all of them lies on its border, and is looked for there among those before it.
std::optional<Fvector> Avoidance::nearest(
    const std::span<const HalfSpace> limits, const Flat& flat, const Fvector& wanted) const
{
    Fvector middle{}, result = wanted;
    for (u32 i = 0; i < flat.count; ++i)
    {
        const auto& [normal, offset] = flat.sides[i];
        middle.mad(normal, offset);
        result.mad(normal, offset - result.dotproduct(normal));
    }
    const float room = m_fastest * m_fastest - middle.square_magnitude();
    if (room < 0.f)
        return std::nullopt;
    if (const Fvector away = result - middle; away.square_magnitude() > room)
        result = middle + away * std::sqrt(room / away.square_magnitude());

    for (size_t i = 0; i < limits.size(); ++i)
    {
        if (result.dotproduct(limits[i].normal) >= limits[i].offset - Slack)
            continue;
        HalfSpace side = limits[i];
        for (u32 k = 0; k < flat.count; ++k)
        {
            const auto& [normal, offset] = flat.sides[k];
            const float share = side.normal.dotproduct(normal);
            side.normal.mad(normal, -share);
            side.offset -= offset * share;
        }
        const float length = side.normal.magnitude();
        if (length < Parallel || flat.count == std::size(flat.sides))
            return std::nullopt;
        Flat border = flat;
        border.sides[border.count++] = {side.normal / length, side.offset / length};
        const std::optional<Fvector> there = nearest(limits.first(i), border, wanted);
        if (!there)
            return std::nullopt;
        result = *there;
    }
    return result;
}

std::optional<Fvector> Avoidance::nearest(const Fvector& wanted, const float allowance) const
{
    svector<HalfSpace, Most + MostWalls> limits;
    for (const HalfSpace& wall : m_walls)
        limits.push_back(wall);
    for (const Other& other : m_others)
        limits.push_back({other.open.normal, other.open.offset - allowance});
    return nearest({limits.begin(), limits.end()}, m_surface, wanted);
}

std::optional<Fvector> Avoidance::fast(const Fvector& wanted) const
{
    std::optional<Fvector> result = nearest(wanted, 0.f);
    const float pace = wanted.magnitude();
    for (u32 i = 0; result && i < 3; ++i)
    {
        const float now = result->magnitude();
        if (now < EPS_L || now > pace * g_yielding->full_pace)
            break;
        const std::optional<Fvector> faster = nearest(*result * (pace / now), 0.f);
        if (!faster)
            break;
        result = faster;
    }
    return result;
}

Fvector Avoidance::velocity(const Fvector& wanted) const
{
    if (std::optional<Fvector> best = fast(wanted))
    {
        // Those who stand in each other's way alike all turn to the right, and go round each other.
        const float enough = wanted.magnitude() * g_yielding->slow;
        const Fvector right = Fvector().crossproduct(m_surface.count ? m_surface.sides[0].normal : Fvector{0.f, 1.f, 0.f}, wanted);
        for (const float degrees : g_yielding->turns)
        {
            if (best->magnitude() > enough)
                break;
            const float turn = deg2rad(degrees);
            const std::optional<Fvector> turned = fast(wanted * std::cos(turn) + right * std::sin(turn));
            if (turned && turned->magnitude() > best->magnitude() * g_yielding->turn_gains)
                best = turned;
        }
        return *best;
    }

    // To stand still is among the answers when all of them are allowed so much.
    float low = 0.f, high = 0.f;
    for (const Other& other : m_others)
        high = std::max(high, other.open.offset);
    Fvector result{};
    for (u32 i = 0; i < 10; ++i)
    {
        const float middle = (low + high) / 2.f;
        const std::optional<Fvector> there = nearest(wanted, middle);
        (there ? high : low) = middle;
        if (there)
            result = *there;
    }
    return result;
}
} // namespace Nav
