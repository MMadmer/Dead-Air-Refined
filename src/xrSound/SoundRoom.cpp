// Copyright (c) 2026 Grizzly
// Released under the MIT licence, see License.txt

#include "stdafx.h"

#include "SoundGeometry.h"
#include "SoundRender_Environment.h"
#include "SoundRoom.h"

#include "xrCore/Tuning.h"

#include <numbers>

namespace
{
constexpr float PI_F = std::numbers::pi_v<float>;

constexpr float EARLY_DELAY_MOST = .3f, LATE_DELAY_MOST = .1f; // the reverb takes no more

// configs\engine\sound_rooms.ltx: this and the table after it.
struct SoundProbeData
{
    u32 rays, bounces;
    float farthest, off_wall, faint, floor, furnished;
    float path, deaf, highs, diffuse, diffuse_rough, reach, extent;
    Fvector2 decay;

    void Read(const Tuning::Section& in)
    {
        in(rays, "rays", 1);
        in(bounces, "bounces");
        in(farthest, "farthest", 1.f);
        in(off_wall, "off_wall");
        in(faint, "faint");
        in(floor, "floor");
        in(furnished, "furnished", 0.f, 1.f);
        in(path, "path", .001f);
        in(decay, "decay", .01f, 100.f);
        in(deaf, "deaf", 1e-30f);
        in(highs, "highs", 0.f, 1.f);
        in(diffuse, "diffuse");
        in(diffuse_rough, "diffuse_rough");
        in(reach, "reach", .001f, 1.f);
        in(extent, "extent", .001f);
    }
};
const Tuning::Table<SoundProbeData> g_sound_probe{"engine_sound_rooms"};

struct SoundRoomsData
{
    float share, share_most, closest, cell, alike;
    float listener_moved, change_takes, glide, energy_glide, louder, focus;
    u32 rays_at_once;
    float rays_a_second;

    void Read(const Tuning::Section& in)
    {
        in(share, "share");
        in(share_most, "share_most", .01f);
        in(closest, "closest");
        in(cell, "cell", .1f);
        in(alike, "alike");
        in(listener_moved, "listener_moved");
        in(change_takes, "change_takes");
        in(glide, "glide", .001f);
        in(rays_at_once, "rays_at_once");
        in(rays_a_second, "rays_a_second");
        in(energy_glide, "energy_glide", .001f);
        in(louder, "louder");
        in(focus, "focus");
    }
};
const Tuning::Table<SoundRoomsData> g_sound_rooms{"engine_sound_rooms_heard"};

std::array<int, 3> cell_of(const Fvector& at)
{
    const float cell = g_sound_rooms->cell;
    return { iFloor(at.x / cell), iFloor(at.y / cell), iFloor(at.z / cell) };
}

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
    const auto near_to = [](float a, float b) { return std::abs(std::log2(a / b)) < g_sound_rooms->alike; };
    return near_to(decay, other.decay) && near_to(reach, other.reach);
}

float SoundRoom::share_most() { return g_sound_rooms->share_most; }

float SoundRoom::share(float distance) const
{
    return std::min(std::min(std::max(distance, g_sound_rooms->closest), extent) / (reach * share_most()), 1.f);
}

bool SoundRoomProbe::running() const { return m_done < g_sound_probe->rays; }

void SoundRoomProbe::begin(const Fvector& at, u32 seed)
{
    *this = {};
    m_at = at;
    m_random.seed(seed, 0x526f6f6d);
    m_done = 0;
}

u32 SoundRoomProbe::step(const SoundGeometry& geometry, const SoundAir& air, u32 rays)
{
    const u32 all = g_sound_probe->rays;
    u32 cast = 0;
    for (; rays && running(); --rays, ++m_done)
    {
        // Fibonacci's directions: any part of them is spread over the whole sphere once they are taken far apart.
        const u32 i = m_done * 29 % all;
        const float y = 1.f - (float(i) + .5f) * (2.f / float(all));
        const float r = std::sqrt(1.f - y * y);
        const float angle = float(i) * PI_F * (3.f - std::sqrt(5.f));
        trace(geometry, air, { r * std::cos(angle), y, r * std::sin(angle) }, cast);
    }
    return cast;
}

void SoundRoomProbe::trace(const SoundGeometry& geometry, const SoundAir& air, const Fvector& direction, u32& cast)
{
    const SoundProbeData& probe = *g_sound_probe;
    const float rays = float(probe.rays);
    Fvector from = m_at, way = direction;
    SoundBands energy{ 1.f / rays, 1.f / rays, 1.f / rays };
    float gone = 0.f;
    for (u32 bounce = 0; bounce < probe.bounces; ++bounce)
    {
        SoundGeometry::Hit hit;
        ++cast;
        ++m_segments;
        if (!geometry.nearest(from, way, probe.farthest, hit))
        {
            ++m_lost;
            return;
        }
        ++m_met;
        m_length += hit.range;
        gone += hit.range;

        const SoundGeometry::Surface& wall = *hit.surface;
        const SoundBands kept = SoundBands::each([&probe](float swallowed, float loss) {
            return std::clamp(1.f - std::max(swallowed, probe.furnished) - decibels_to_energy(-loss), 0.f, 1.f);
        }, wall.absorption, wall.loss);
        m_swallowed += SoundBands{ 1.f, 1.f, 1.f } + kept * -1.f;
        m_scattered += wall.scattering;
        energy = SoundBands::each([](float a, float b) { return a * b; }, energy, kept);
        if (energy.mid * rays < probe.faint)
            return;

        // What the wall throws back to the place, as a matt one does.
        const Fvector at = Fvector(from).mad(way, hit.range).mad(hit.normal, probe.off_wall);
        Fvector back;
        back.sub(m_at, at);
        const float distance = back.magnitude();
        const float facing = distance > EPS_L ? hit.normal.dotproduct(back) / distance : 1.f;
        const bool ground = !bounce && hit.normal.y > probe.floor;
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
            if (bounce + 1 == probe.bounces)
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
    const SoundProbeData& probe = *g_sound_probe;
    SoundRoom room;
    room.reach = room.extent = probe.farthest;
    if (!m_met)
        return room;

    const float met = float(m_met), segments = float(m_segments);
    const float path = std::max(m_length / met, probe.path);
    // What a way from wall to wall costs, the ways into the open among them.
    const SoundBands lost = (m_swallowed + SoundBands{ 1.f, 1.f, 1.f } * float(m_lost)) * (1.f / segments);
    const auto lasts = [path, &air, &probe](float share, float loss) {
        const float a_second =
            air.speed() * (-std::log(1.f - std::min(share, .99f)) / path + loss * std::numbers::ln10_v<float> / 10.f);
        return std::clamp(13.8f / a_second, probe.decay.x, probe.decay.y);
    };
    const SoundBands decay = SoundBands::each(lasts, lost, air.loss());

    // What would have come after the last bounce that was followed.
    const SoundBands late = m_late + SoundBands::each([](float last, float share) {
        return last * (1.f - share) / std::max(share, .02f);
    }, m_last, lost);
    const SoundBands all = m_early + late;
    if (all.mid < probe.deaf)
        return room;

    room.gain = 1.f;
    room.highs = std::clamp(all.high / all.mid, probe.highs, 1.f); // the shelf has half of its decibels there
    room.decay = .5f * (decay.low + decay.mid);
    room.decay_highs = std::clamp(decay.high / room.decay, .1f, 1.f);
    room.early = g_sound_rooms->share * std::sqrt(m_early.mid / all.mid);
    if (m_early_weight > 0.f)
    {
        room.early_delay = std::min(m_early_time / m_early_weight, EARLY_DELAY_MOST);
        room.early_from.mul(m_early_from, 1.f / m_early_weight);
    }
    room.late = g_sound_rooms->share * std::sqrt(late.mid / all.mid);
    room.late_delay = std::min(path / air.speed(), LATE_DELAY_MOST);
    room.diffusion = std::clamp(probe.diffuse + probe.diffuse_rough * m_scattered / met, 0.f, 1.f);
    room.reach = std::clamp(1.f / std::sqrt(all.mid), probe.reach, probe.farthest);
    room.extent = probe.extent * path;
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
    const std::array<int, 3> place = cell_of(at);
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
        m_cells[i] = { .place = cell_of(at), .used = true };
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
        std::max(heard.energy, heard.wanted) * g_sound_rooms->louder > energy)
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
        const float share = 1.f - std::exp(-dt / g_sound_rooms->energy_glide);
        if (heard.wanted > 0.f)
        {
            heard.left = heard.now.decay;
            Fvector from = Fvector(heard.from).mul(g_sound_rooms->focus / heard.wanted);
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
    const SoundRoomsData& rooms = *g_sound_rooms;
    ++m_update;
    m_rays = 0;
    // A door that is opening is another room every frame: one look at it a while after is enough.
    if (std::exchange(m_state, geometry.state()) != geometry.state() && m_stale <= 0.f)
        m_stale = rooms.change_takes;
    if (m_stale > 0.f && (m_stale -= dt) <= 0.f)
        forget();
    take_slots(dt);

    if (!m_is_authored)
    {
        if (!measured || !geometry)
            m_aim = {};
        else
        {
            if (!m_near.running() && m_near_at.distance_to(m_listener) > rooms.listener_moved)
                m_near.begin(m_near_at = m_listener, 1);
            if (m_near.running())
            {
                m_rays += m_near.step(geometry, air,
                    m_settled ? m_near_pace.take(dt, rooms.rays_a_second, rooms.rays_at_once) : g_sound_probe->rays);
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
            m_rays += m_far.step(geometry, air, m_far_pace.take(dt, rooms.rays_a_second, rooms.rays_at_once));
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
        m_heard[0].now.glide(m_aim, 1.f - std::exp(-dt / rooms.glide));
    else
        m_heard[0].now = m_aim;
}
