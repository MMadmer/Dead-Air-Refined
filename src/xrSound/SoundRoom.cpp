// Copyright (c) 2026 Grizzly
// Released under the MIT licence, see License.txt

#include "stdafx.h"

#include "SoundGeometry.h"
#include "SoundRender_Environment.h"
#include "SoundRoom.h"

#include <numbers>

namespace
{
constexpr float PI_F = std::numbers::pi_v<float>;

// The probe.
constexpr float FARTHEST = 120.f; // metres a wall is looked for at
constexpr u32 BOUNCES = 8;
constexpr float OFF_WALL = .02f;
constexpr float FAINT = 1e-4f; // of a ray's energy: it is over
constexpr float FLOOR = .7f;   // how much a surface faces up to be one
// Levels are bare: what stands and hangs in a room swallows its share as well.
constexpr float FURNISHED = .08f;
constexpr float DECAY_LEAST = .15f, DECAY_MOST = 8.f;
constexpr float EARLY_DELAY_MOST = .3f, LATE_DELAY_MOST = .1f; // the reverb takes no more
constexpr float DEAF = 1e-7f; // energy

// How much of the reverberation that physics gives is heard: a recording has a place of its own in it already.
constexpr float ROOM_SHARE = .4f;
constexpr float CLOSEST = .5f; // metres

constexpr float LISTENER_MOVED = .75f; // metres after which his room is measured anew
constexpr float CHANGE_TAKES = .4f;    // seconds from a change of the walls until the rooms are measured anew
constexpr float ROOM_GLIDE = .5f;      // seconds to 63 % of a change
constexpr u32 PROBE_RAYS = 16;         // of each of the two at an update at most
constexpr float PROBE_RAYS_A_SECOND = 1000.f;
constexpr float ENERGY_GLIDE = .3f;
constexpr float LOUDER = 2.f; // a room takes the slot of another when so much more of it is heard
constexpr float FOCUS = .8f;  // of what comes through an opening

float lerp_to(float a, float b, float t) { return a + (b - a) * t; }

float reverb_level(float level, float most)
{
    return std::clamp(level <= -10000.f ? 0.f : std::pow(10.f, level / 2000.f), 0.f, most);
}
} // namespace

SoundRoom SoundRoom::authored(const CSoundRender_Environment& env)
{
    SoundRoom room;
    room.gain = reverb_level(env.Room, 1.f);
    room.highs = reverb_level(env.RoomHF, 1.f);
    room.decay = env.DecayTime;
    room.decay_highs = env.DecayHFRatio;
    room.early = reverb_level(env.Reflections, 3.16f);
    room.early_delay = env.ReflectionsDelay;
    room.late = reverb_level(env.Reverb, 10.f);
    room.late_delay = env.ReverbDelay;
    room.diffusion = env.EnvironmentDiffusion;
    room.extent = env.EnvironmentSize;
    // Of a cube of that size.
    room.reach = .057f * std::sqrt(env.EnvironmentSize * env.EnvironmentSize * env.EnvironmentSize / env.DecayTime);
    return room;
}

void SoundRoom::glide(const SoundRoom& to, float t)
{
    // Silence has no shape: what comes out of it is there at once.
    if (gain <= 0.f)
    {
        *this = to;
        gain = 0.f;
    }
    const float keep = to.gain > 0.f ? t : 0.f;
    gain = lerp_to(gain, to.gain, t);
    if (gain < 1e-4f && to.gain <= 0.f)
        gain = 0.f;
    highs = lerp_to(highs, to.highs, keep);
    decay = lerp_to(decay, to.decay, keep);
    decay_highs = lerp_to(decay_highs, to.decay_highs, keep);
    early = lerp_to(early, to.early, keep);
    early_delay = lerp_to(early_delay, to.early_delay, keep);
    early_from.lerp(Fvector(early_from), to.early_from, keep);
    late = lerp_to(late, to.late, keep);
    late_delay = lerp_to(late_delay, to.late_delay, keep);
    diffusion = lerp_to(diffusion, to.diffusion, keep);
    reach = lerp_to(reach, to.reach, keep);
    extent = lerp_to(extent, to.extent, keep);
}

bool SoundRoom::like(const SoundRoom& other) const
{
    const auto near_to = [](float a, float b) { return std::abs(std::log2(a / b)) < .3f; };
    return near_to(decay, other.decay) && near_to(reach, other.reach);
}

float SoundRoom::share(float distance) const
{
    return std::min(std::min(std::max(distance, CLOSEST), extent) / (reach * SHARE_MOST), 1.f);
}

void SoundRoomProbe::begin(const Fvector& at, u32 seed)
{
    *this = {};
    m_at = at;
    m_random.seed(seed, 0x526f6f6d);
    m_done = 0;
}

u32 SoundRoomProbe::step(const SoundGeometry& geometry, const SoundAir& air, u32 rays)
{
    u32 cast = 0;
    for (; rays && running(); --rays, ++m_done)
    {
        // Fibonacci's directions: any part of them is spread over the whole sphere once they are taken far apart.
        const u32 i = m_done * 29 % RAYS;
        const float y = 1.f - (float(i) + .5f) * (2.f / RAYS);
        const float r = std::sqrt(1.f - y * y);
        const float angle = float(i) * PI_F * (3.f - std::sqrt(5.f));
        trace(geometry, air, { r * std::cos(angle), y, r * std::sin(angle) }, cast);
    }
    return cast;
}

void SoundRoomProbe::trace(const SoundGeometry& geometry, const SoundAir& air, const Fvector& direction, u32& cast)
{
    Fvector from = m_at, way = direction;
    SoundBands energy{ 1.f / RAYS, 1.f / RAYS, 1.f / RAYS };
    float gone = 0.f;
    for (u32 bounce = 0; bounce < BOUNCES; ++bounce)
    {
        SoundGeometry::Hit hit;
        ++cast;
        ++m_segments;
        if (!geometry.nearest(from, way, FARTHEST, hit))
        {
            ++m_lost;
            return;
        }
        ++m_met;
        m_length += hit.range;
        gone += hit.range;

        const SoundGeometry::Surface& wall = *hit.surface;
        const SoundBands kept = SoundBands::each([](float swallowed, float loss) {
            return std::clamp(1.f - std::max(swallowed, FURNISHED) - decibels_to_energy(-loss), 0.f, 1.f);
        }, wall.absorption, wall.loss);
        m_swallowed += SoundBands{ 1.f, 1.f, 1.f } + kept * -1.f;
        m_scattered += wall.scattering;
        energy = SoundBands::each([](float a, float b) { return a * b; }, energy, kept);
        if (energy.mid * RAYS < FAINT)
            return;

        // What the wall throws back to the place, as a matt one does.
        const Fvector at = Fvector(from).mad(way, hit.range).mad(hit.normal, OFF_WALL);
        Fvector back;
        back.sub(m_at, at);
        const float distance = back.magnitude();
        const float facing = distance > EPS_L ? hit.normal.dotproduct(back) / distance : 1.f;
        const bool ground = !bounce && hit.normal.y > FLOOR;
        if (facing > 0.f && !ground && (!bounce || (++cast, geometry.clear(at, m_at))))
        {
            const float spread = 4.f * facing / _sqr(std::max(distance, 1.f));
            const SoundBands heard = SoundBands::each([](float e, float loss) {
                return e * decibels_to_energy(-loss);
            }, energy * spread, air.loss() * (gone + distance));
            if (bounce)
                m_late += heard;
            else
            {
                m_early += heard;
                m_early_time += heard.mid * (gone + distance) / air.speed();
                m_early_weight += heard.mid;
                m_early_from.mad(direction, heard.mid);
            }
            if (bounce + 1 == BOUNCES)
                m_last += heard;
        }

        // On, as from a matt wall again.
        Fvector scatter;
        const float y = m_random.unit() * 2.f - 1.f;
        const float angle = m_random.unit() * 2.f * PI_F;
        const float r = std::sqrt(1.f - y * y);
        scatter.set(r * std::cos(angle), y, r * std::sin(angle));
        way = Fvector(hit.normal).add(scatter);
        if (way.square_magnitude() < EPS_L)
            way = hit.normal;
        way.normalize();
        from = at;
    }
}

SoundRoom SoundRoomProbe::room(const SoundAir& air) const
{
    SoundRoom room;
    room.reach = room.extent = FARTHEST;
    if (!m_met)
        return room;

    const float met = float(m_met), segments = float(m_segments);
    const float path = std::max(m_length / met, .3f);
    // What a way from wall to wall costs, the ways into the open among them.
    const SoundBands lost = (m_swallowed + SoundBands{ 1.f, 1.f, 1.f } * float(m_lost)) * (1.f / segments);
    const auto lasts = [path, &air](float share, float loss) {
        const float a_second =
            air.speed() * (-std::log(1.f - std::min(share, .99f)) / path + loss * std::numbers::ln10_v<float> / 10.f);
        return std::clamp(13.8f / a_second, DECAY_LEAST, DECAY_MOST);
    };
    const SoundBands decay = SoundBands::each(lasts, lost, air.loss());

    // What would have come after the last bounce that was followed.
    const SoundBands late = m_late + SoundBands::each([](float last, float share) {
        return last * (1.f - share) / std::max(share, .02f);
    }, m_last, lost);
    const SoundBands all = m_early + late;
    if (all.mid < DEAF)
        return room;

    room.gain = 1.f;
    room.highs = std::clamp(all.high / all.mid, .03f, 1.f); // the shelf has half of its decibels there
    room.decay = .5f * (decay.low + decay.mid);
    room.decay_highs = std::clamp(decay.high / room.decay, .1f, 1.f);
    room.early = ROOM_SHARE * std::sqrt(m_early.mid / all.mid);
    if (m_early_weight > 0.f)
    {
        room.early_delay = std::min(m_early_time / m_early_weight, EARLY_DELAY_MOST);
        room.early_from.mul(m_early_from, 1.f / m_early_weight);
    }
    room.late = ROOM_SHARE * std::sqrt(late.mid / all.mid);
    room.late_delay = std::min(path / air.speed(), LATE_DELAY_MOST);
    room.diffusion = std::clamp(.7f + 2.f * m_scattered / met, 0.f, 1.f);
    room.reach = std::clamp(1.f / std::sqrt(all.mid), .3f, FARTHEST);
    room.extent = 3.f * path;
    return room;
}

void SoundRooms::forget()
{
    for (Cell& cell : m_cells)
        cell = {};
    for (Heard& heard : m_heard)
        heard.cell = -1;
    m_near = m_far = {};
    m_near_at.set(flt_max, flt_max, flt_max);
    m_far_cell = -1;
}

void SoundRooms::reset()
{
    forget();
    m_settled = false;
}

void SoundRooms::set_authored(const SoundRoom* room)
{
    m_is_authored = room;
    if (room)
        m_aim = *room;
}

int SoundRooms::find(const Fvector& at) const
{
    const std::array place{ iFloor(at.x / CELL), iFloor(at.y / CELL), iFloor(at.z / CELL) };
    for (u32 i = 0; i < KEPT; ++i)
        if (m_cells[i].used && m_cells[i].place == place)
            return int(i);
    return -1;
}

const SoundRoom* SoundRooms::around(const Fvector& at, float importance)
{
    int i = find(at);
    if (i < 0)
    {
        i = 0;
        for (u32 k = 1; k < KEPT && m_cells[i].used; ++k)
            if (!m_cells[k].used || m_cells[k].asked < m_cells[i].asked)
                i = int(k);
        if (m_cells[i].used && m_cells[i].asked + 1 >= m_update)
            return nullptr;
        for (Heard& heard : m_heard)
            if (heard.cell == i)
                heard.cell = -1;
        if (m_far_cell == i)
            m_far_cell = -1;
        m_cells[i] = { .place = { iFloor(at.x / CELL), iFloor(at.y / CELL), iFloor(at.z / CELL) }, .used = true };
        if (m_far_cell < 0)
        {
            m_far_cell = i;
            const auto& [x, y, z] = m_cells[i].place;
            m_far.begin(at, u32(x) * 73856093 ^ u32(y) * 19349663 ^ u32(z) * 83492791);
        }
    }
    Cell& cell = m_cells[i];
    cell.importance = cell.asked == m_update ? std::max(cell.importance, importance) : importance;
    cell.asked = m_update;
    if (!cell.known && m_far_cell < 0)
    {
        m_far_cell = i;
        m_far.begin(at, u32(i));
    }
    return cell.known ? &cell.room : nullptr;
}

u8 SoundRooms::hear(const Fvector& at, float energy, const Fvector& direction)
{
    const int i = find(at);
    if (i < 0 || !m_cells[i].known)
        return NONE;
    for (u32 slot = 1; slot < HEARD; ++slot)
    {
        Heard& heard = m_heard[slot];
        if (heard.cell < 0 || (heard.cell != i && !m_cells[heard.cell].room.like(m_cells[i].room)))
            continue;
        heard.wanted += energy;
        heard.from.mad(direction, energy);
        return u8(slot);
    }
    // A free one, or that of a room that is hardly heard any more.
    u32 best = 1;
    for (u32 slot = 2; slot < HEARD; ++slot)
        if (std::max(m_heard[slot].energy, m_heard[slot].wanted) < std::max(m_heard[best].energy, m_heard[best].wanted))
            best = slot;
    Heard& heard = m_heard[best];
    if (heard.cell >= 0 && (heard.left > 0.f || heard.wanted > 0.f) &&
        std::max(heard.energy, heard.wanted) * LOUDER > energy)
        return NONE;
    heard.cell = i;
    heard.now = m_cells[i].room;
    heard.energy = heard.wanted = energy;
    heard.from.mul(direction, energy);
    return u8(best);
}

void SoundRooms::take_slots(float dt)
{
    for (u32 slot = 1; slot < HEARD; ++slot)
    {
        Heard& heard = m_heard[slot];
        const float share = 1.f - std::exp(-dt / ENERGY_GLIDE);
        if (heard.wanted > 0.f)
        {
            heard.left = heard.now.decay;
            Fvector from = Fvector(heard.from).mul(FOCUS / heard.wanted);
            heard.now.late_from.lerp(Fvector(heard.now.late_from), from, share);
            heard.now.early_from = heard.now.late_from;
        }
        else
            heard.left = std::max(heard.left - dt, 0.f);
        heard.energy = lerp_to(heard.energy, heard.wanted, share);
        heard.wanted = 0.f;
        heard.from.set(0.f, 0.f, 0.f);
    }
}

void SoundRooms::update(
    const SoundGeometry& geometry, const SoundAir& air, float dt, bool measured, bool log)
{
    ++m_update;
    m_rays = 0;
    // A door that is opening is another room every frame: one look at it a while after is enough.
    if (std::exchange(m_state, geometry.state()) != geometry.state() && m_stale <= 0.f)
        m_stale = CHANGE_TAKES;
    if (m_stale > 0.f && (m_stale -= dt) <= 0.f)
        forget();
    take_slots(dt);

    if (!m_is_authored)
    {
        if (!measured || !geometry)
            m_aim = {};
        else
        {
            if (!m_near.running() && m_near_at.distance_to(m_listener) > LISTENER_MOVED)
                m_near.begin(m_near_at = m_listener, 1);
            if (m_near.running())
            {
                m_rays += m_near.step(geometry, air,
                    m_settled ? m_near_pace.take(dt, PROBE_RAYS_A_SECOND, PROBE_RAYS) : SoundRoomProbe::RAYS);
                if (!m_near.running())
                {
                    m_aim = m_near.room(air);
                    if (log)
                        Msg("* [snd_env] open %.2f path %.1f m -> decay %.2f s (highs %.2f), as loud as the source at "
                            "%.1f m, early %.2f at %.3f s, late %.2f at %.3f s", m_near.open(), m_near.path(),
                            m_aim.decay, m_aim.decay_highs, m_aim.reach, m_aim.early, m_aim.early_delay, m_aim.late,
                            m_aim.late_delay);
                }
            }
        }
    }
    else
        m_near_at.set(flt_max, flt_max, flt_max);

    if (m_far_cell >= 0)
    {
        if (measured && geometry)
            m_rays += m_far.step(geometry, air, m_far_pace.take(dt, PROBE_RAYS_A_SECOND, PROBE_RAYS));
        if (!m_far.running())
        {
            Cell& cell = m_cells[m_far_cell];
            cell.room = m_far.room(air);
            cell.known = true;
        }
        if (!m_far.running() || !measured || !geometry)
            m_far_cell = -1;
    }

    if (std::exchange(m_settled, true))
        m_heard[0].now.glide(m_aim, 1.f - std::exp(-dt / ROOM_GLIDE));
    else
        m_heard[0].now = m_aim;
}
