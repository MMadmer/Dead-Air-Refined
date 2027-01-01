// Copyright (c) 2026 Grizzly
// Released under the MIT licence, see License.txt

#include "stdafx.h"

#include "SoundGeometry.h"
#include "SoundSky.h"

#include "xrCore/Tuning.h"

#include <numbers>

namespace
{
// configs\engine\sound_open_air.ltx
struct SoundOpenAirData
{
    float outside, off_a_wall, steepest;
    u32 rays_at_once;
    float rays_a_second, rays_a_second_standing, stands, glide;
    float up_from, up_over, sided;

    void Read(const Tuning::Section& in)
    {
        in(outside, "outside");
        in(off_a_wall, "off_a_wall");
        in(steepest, "steepest", 0.f, 1.f);
        in(rays_at_once, "rays_at_once");
        in(rays_a_second, "rays_a_second");
        in(rays_a_second_standing, "rays_a_second_standing");
        in(stands, "stands");
        in(glide, "glide", .001f);
        in(up_from, "up_from");
        in(up_over, "up_over", .001f);
        in(sided, "sided", .001f);
    }
};
const Tuning::Table<SoundOpenAirData> g_sound_open_air{"engine_sound_open_air"};

constexpr float FULL_TURN = 2.f * std::numbers::pi_v<float>;

float decibels(float energy) { return -10.f * std::log10(std::clamp(energy, g_sound_air->silence, 1.f)); }

void approach(float& value, float aim, float share) { value += (aim - value) * share; }
} // namespace

void SoundSky::update(const SoundGeometry& geometry, const Fvector& listener, float dt)
{
    m_rays = 0;
    // Where there is no sky, what is all round is not outside.
    if (!geometry.has_sky())
    {
        if (m_known)
            reset();
        return;
    }
    const SoundOpenAirData& air = *g_sound_open_air;
    const u32 state = geometry.state();
    if (std::exchange(m_state, state) != state || m_at.distance_to(listener) > air.stands)
    {
        m_at = listener;
        m_to_ask = 2 * RAYS;
    }
    const float a_second = m_to_ask ? air.rays_a_second : air.rays_a_second_standing;
    const u32 rays = m_known ? m_pace.take(dt, a_second, air.rays_at_once) : RAYS;
    m_to_ask -= std::min(m_to_ask, rays);
    for (u32 i = 0; i < rays; ++i)
    {
        trace(geometry, listener, m_done);
        if (++m_done == RAYS)
            finish();
    }
    follow(1.f - std::exp(-dt / air.glide));
}

void SoundSky::trace(const SoundGeometry& geometry, const Fvector& from, u32 ray)
{
    const SoundOpenAirData& air = *g_sound_open_air;
    // The rays of a part lie in a grid over it and go through the parts in turns.
    const u32 number = ray % PARTS, cell = ray / PARTS;
    const float across = (float(cell % ACROSS) + m_random.unit()) / float(ACROSS);
    const float upward = (float(cell / ACROSS) + m_random.unit()) / float(UPWARD);
    const bool overhead = number == OVERHEAD;
    const float sine = overhead ? air.steepest + (1.f - air.steepest) * upward : air.steepest * upward;
    const float turn = FULL_TURN * (overhead ? across : (float(number) + across - .5f) / float(SIDES));
    const float level = std::sqrt(1.f - sine * sine);
    const Fvector way{ std::sin(turn) * level, sine, std::cos(turn) * level };

    // Outside is what has the sky over it: the far wall of a street as much as the street.
    SoundGeometry::Hit hit;
    ++m_rays;
    const bool stopped = geometry.nearest(from, way, air.outside, hit);
    bool open = !stopped;
    if (stopped && !overhead)
    {
        const Fvector at = Fvector(from).mad(way, hit.range).mad(hit.normal, air.off_a_wall);
        ++m_rays;
        open = geometry.clear(at, Fvector(at).add(Fvector{ 0.f, g_sound_open_place->above, 0.f }));
    }

    SoundBands loss;
    if (!open)
    {
        ++m_rays;
        loss = geometry.cross(from, Fvector(from).mad(way, air.outside)).loss;
    }
    const SoundBands energy{ decibels_to_energy(-loss.low), decibels_to_energy(-loss.mid),
        decibels_to_energy(-loss.high) };
    Part& part = m_sum[number];
    part.energy += energy;
    if (open)
    {
        part.open += 1.f;
        part.from.add(way);
    }
    if (overhead && stopped)
    {
        m_roof_sum.cover += 1.f;
        m_roof_sum.height += hit.range * sine;
        m_roof_sum.through += energy.mid;
    }
}

void SoundSky::finish()
{
    constexpr float share = 1.f / float(RAYS_OF_A_PART);
    for (u32 i = 0; i < PARTS; ++i)
    {
        Part& sum = m_sum[i];
        m_aim[i] = { sum.energy * share, sum.open * share, sum.from.normalize_safe() };
        sum = {};
    }
    const float covered = m_roof_sum.cover;
    m_roof_aim = {
        .cover = covered * share,
        .height = covered > 0.f ? m_roof_sum.height / covered : 0.f,
        .through = covered > 0.f ? m_roof_sum.through / covered : 0.f,
    };
    m_roof_sum = {};
    m_done = 0;
    if (!std::exchange(m_known, true))
        follow(1.f);
}

void SoundSky::follow(float share)
{
    if (!m_known)
        return;
    SoundBands all;
    for (u32 i = 0; i < PARTS; ++i)
    {
        Part& now = m_parts[i];
        const Part& aim = m_aim[i];
        now.energy += (aim.energy + now.energy * -1.f) * share;
        approach(now.open, aim.open, share);
        now.from.lerp(Fvector(now.from), aim.from, share);
        all += now.energy;
    }
    const auto less = [](float energy, float) { return decibels(energy / float(PARTS)); };
    m_all = SoundBands::each(less, all, {});
    approach(m_roof.cover, m_roof_aim.cover, share);
    // Out from under a roof its last height stays while it goes out of hearing.
    if (m_roof_aim.cover > 0.f)
    {
        const bool first = m_roof.height <= 0.f;
        approach(m_roof.height, m_roof_aim.height, first ? 1.f : share);
        approach(m_roof.through, m_roof_aim.through, first ? 1.f : share);
    }
}

SoundSky::Blend SoundSky::blend(const Fvector& direction)
{
    float turn = std::atan2(direction.x, direction.z) / FULL_TURN * float(SIDES);
    if (turn < 0.f)
        turn += float(SIDES);
    const u32 side = u32(turn);
    const float up = std::clamp((direction.y - g_sound_open_air->up_from) / g_sound_open_air->up_over, 0.f, 1.f);
    return { side % SIDES, (side + 1) % SIDES, turn - float(side), up };
}

SoundBands SoundSky::loss(const Fvector& direction) const
{
    if (!m_known)
        return {};
    const Blend b = blend(direction);
    const SoundBands sides =
        m_parts[b.side].energy * (1.f - b.between) + m_parts[b.next].energy * b.between;
    const SoundBands energy = sides * (1.f - b.up) + m_parts[OVERHEAD].energy * b.up;
    return SoundBands::each([](float e, float) { return decibels(e); }, energy, {});
}

Fvector SoundSky::direction(const Fvector& straight) const
{
    if (!m_known)
        return straight;
    const Blend b = blend(straight);
    const auto heard = [&straight](const Part& part) {
        return Fvector().lerp(part.from, straight, part.open);
    };
    Fvector sides, all;
    sides.lerp(heard(m_parts[b.side]), heard(m_parts[b.next]), b.between);
    all.lerp(sides, heard(m_parts[OVERHEAD]), b.up);
    // Of what comes through closed walls alone nothing tells more than where it is.
    const float length = all.magnitude();
    return length > g_sound_open_air->sided ? all.div(length) : straight;
}
