// Copyright (c) 2026 Grizzly
// Released under the MIT licence, see License.txt

#include "stdafx.h"

#include "env/Wind.h"

#include "IGame_Level.h"
#include "perlin.h"

// The field of gusts, one text for the shaders and for the engine.
#include "../../../packaging/dead-air-x64/compatibility/gamedata/shaders/r3/da_wind_core.h"

int ps_e_wind_dbg = 0;

namespace env
{
WindSettings wind_settings;

namespace
{
constexpr float wind_tick = 1.f / 60.f;
// Metres per second of air by one unit of a source's amplitude: a grenade that flattens the grass sends a can rolling.
constexpr float motor_push = 6.f;
// How fast the ring of a blast runs, m/s. The real front is too fast to be seen; the shader rebuilds each plant's
// spring-back behind the ring from the same number (r3\da_wind_motors.h).
constexpr float blast_speed = 22.f;
// The walkers may hold this many of the slots: the rest is always there for a blast or a shot.
constexpr u32 max_presses = 6;

// Smooth value noise over an integer lattice, 0..1.
float value_noise(float x)
{
    const float i = floorf(x);
    const float f = x - i;
    const float s = f * f * (3.f - 2.f * f);
    const auto h = [](float n)
    {
        const float v = sinf(n * 127.1f) * 43758.5453f;
        return v - floorf(v);
    };
    return h(i) * (1.f - s) + h(i + 1.f) * s;
}

bool occluded(const Fvector& start, const Fvector& direction, float range)
{
    // The first blocker is enough. (RayTest is no substitute: it takes back faces, which RayPick rejects.)
    static thread_local CDB::COLLIDER collider;
    collider.ray_query(CDB::OPT_ONLYFIRST | CDB::OPT_CULL, g_pWorld->ObjectSpace.GetStaticModel(), start, direction, range);
    if (!collider.r_count())
        return false;
    if (collider.r_begin()->range < range)
        return true;
    // RayPick excludes the exact far end: a hit there must not hide a nearer one.
    collide::rq_result hit;
    return g_pWorld->ObjectSpace.RayPick(start, direction, range, collide::rqtStatic, hit, nullptr);
}

struct MotorRow
{
    const float* pos;
    const float* par;
    bool shot() const { return par[3] > 0.5f; }
    bool blast() const { return par[3] < -0.5f; }
    bool live() const { return pos[3] > 0.f && _abs(par[0]) > 0.001f; }
};
MotorRow row_of(const WindFrame& wind, u32 i) { return {wind.motor_pos[i / 4].m[i % 4], wind.motor_par[i / 4].m[i % 4]}; }

// The share of a blast's strength left at a distance: 1/R from a quarter of its reach, nothing at the reach.
float blast_falloff(float reach, float dist)
{
    return std::min(1.1f, (0.25f * reach) / std::max(dist, 0.5f)) * clampr((reach - dist) / (0.30f * reach), 0.f, 1.f);
}
// The spring-back of what the ring has passed, by the way it has run since.
float blast_spring(float behind)
{
    const float tau = behind * (1.f / blast_speed);
    return expf(-tau * 3.5f) * cosf(tau * 9.f);
}
} // namespace

//--------------------------------------------------------------------------------------------------------------------
// The questions
//--------------------------------------------------------------------------------------------------------------------
float WindFrame::SpeedMs() const { return norm * DA_WIND_MS_PER_NORM; }
float WindFrame::GustAt(float x, float z) const { return da_wind_field_gust(x, z, field_ofs.x, field_ofs.y); }
float WindFrame::DeviationAt(float x, float z) const { return da_wind_field_dev(x, z, field_ofs.x, field_ofs.y); }
float WindFrame::FieldAt(float x, float z) const { return da_wind_field_amp(GustAt(x, z)); }

Fvector WindFrame::MotorsPushAt(const Fvector& p, bool local) const
{
    // The shader's da_wind_motors_bend with its direction: a ring pushes out from its centre, a shot drags along itself.
    Fvector out{0.f, 0.f, 0.f};
    for (u32 i = 0; i < motors; ++i)
    {
        const MotorRow m = row_of(*this, i);
        if (!m.live() || (!local && !m.blast()))
            continue;
        float dx = p.x - m.pos[0];
        float dz = p.z - m.pos[2];
        if (m.shot())
        {
            const float along = clampr(dx * m.par[1] + dz * m.par[2], 0.f, m.pos[3]);
            dx -= m.par[1] * along;
            dz -= m.par[2] * along;
            const float dist = _sqrt(dx * dx + dz * dz);
            const float dy = m.pos[1] + (m.par[3] - 1.f) * along - p.y;
            const float dist3 = _sqrt(dist * dist + dy * dy);
            if (dist3 > 0.45f)
                continue;
            const float t = dist3 * (1.f / 0.16f);
            const float w = expf(-t * t) * m.par[0] * motor_push;
            out.x += m.par[1] * w;
            out.z += m.par[2] * w;
            continue;
        }
        const float dist = _sqrt(dx * dx + dz * dz);
        if (dist > m.pos[3] + m.par[2] * 2.f || dist < 0.001f)
            continue;
        const float amp = m.blast() ? m.par[0] * blast_falloff(m.pos[3], dist) : m.par[0];
        const float t = (dist - m.par[1]) / m.par[2];
        const float w = m.blast() && dist < m.par[1] ? blast_spring(m.par[1] - dist) : expf(-t * t);
        const float k = w * amp * motor_push / dist;
        out.x += dx * k;
        out.z += dz * k;
    }
    return out;
}

float WindFrame::MotorsShakeAt(const Fvector& p) const
{
    // The shader's gates of height and distance kept, so what is heard is what is seen to bend.
    float total = 0.f;
    for (u32 i = 0; i < motors; ++i)
    {
        const MotorRow m = row_of(*this, i);
        if (!m.live())
            continue;
        float dx = p.x - m.pos[0];
        float dz = p.z - m.pos[2];
        if (m.shot())
        {
            const float along = clampr(dx * m.par[1] + dz * m.par[2], 0.f, m.pos[3]);
            dx -= m.par[1] * along;
            dz -= m.par[2] * along;
            const float dist = _sqrt(dx * dx + dz * dz);
            const float trace_y = m.pos[1] + (m.par[3] - 1.f) * along;
            const float t = dist * (1.f / 0.16f);
            total += _abs(m.par[0]) * expf(-t * t) * clampr(1.f - (trace_y - p.y - 0.7f) / 1.1f, 0.f, 1.f);
            continue;
        }
        const float dist = _sqrt(dx * dx + dz * dz);
        if (dist > m.pos[3] + m.par[2] * 2.f)
            continue;
        const float amp = m.blast() ? _abs(m.par[0]) * blast_falloff(m.pos[3], dist) : _abs(m.par[0]);
        const float t = (dist - m.par[1]) / m.par[2];
        total += amp * (m.blast() && dist < m.par[1] ? _abs(blast_spring(m.par[1] - dist)) : expf(-t * t));
    }
    return total;
}

Fvector WindFrame::At(const Fvector& pos, float height_above_ground, bool local) const
{
    const float heading = dir + da_wind_dev_angle(DeviationAt(pos.x, pos.z), norm);
    const float speed = SpeedMs() * FieldAt(pos.x, pos.z) * da_wind_profile(height_above_ground, roughness);
    Fvector v;
    v.set(_sin(heading) * speed, 0.f, _cos(heading) * speed);
    v.mad(surge, motor_push);
    v.add(MotorsPushAt(pos, local));
    return v;
}

float WindFrame::Exposure(const Fvector& pos) const
{
    if (!g_pWorld)
        return 0.f;
    Fvector start = pos;
    start.y += 0.8f; // over the caller's own capsule and the ground
    if (occluded(start, {0.f, 1.f, 0.f}, 35.f))
        return 0.f;
    // The air comes from where the wind blows from.
    return occluded(start, {-_sin(dir), 0.f, -_cos(dir)}, 12.f) ? 0.35f : 1.f;
}

bool Sheltered(const Fvector& pos)
{
    if (!g_pWorld)
        return true;
    Fvector start = pos;
    start.y += 0.6f; // over the caller's own capsule and the ground
    return occluded(start, {0.f, 1.f, 0.f}, 35.f);
}

//--------------------------------------------------------------------------------------------------------------------
// The service
//--------------------------------------------------------------------------------------------------------------------
Wind::Wind() : m_gust_noise(xr_make_unique<CPerlinNoise1D>(::Random.randI(0, 0xffff)))
{
    m_gust_noise->SetOctaves(2);
    m_gust_noise->SetAmplitude(0.66666f);
}

Wind::~Wind() = default;

float Wind::Random()
{
    m_random ^= m_random << 13;
    m_random ^= m_random >> 17;
    m_random ^= m_random << 5;
    return float(m_random & 0xFFFFFFu) * (1.f / 16777216.f);
}

void Wind::Load()
{
    m_profiles.clear();
    m_profile_of = shared_str{};
    string_path path;
    FS.update_path(path, "$game_config$", "dead_air_x64_wind.ltx");
    if (!FS.exist(path))
    {
        Msg("! [wind] dead_air_x64_wind.ltx not found - weather wind profiles disabled");
        return;
    }
    const CInifile ini(path, true);
    if (ini.section_exist("wind_profiles"))
    {
        for (const auto& item : ini.r_section("wind_profiles").Data)
            if (item.first.size() && item.second.size())
                m_profiles.emplace_back(item.first.c_str(), float(atof(item.second.c_str())));
        // The longest first, so "veryfoggy" is tried before "foggy".
        std::sort(m_profiles.begin(), m_profiles.end(),
            [](const auto& a, const auto& b) { return a.first.size() > b.first.size(); });
        Msg("* [wind] %u weather wind profile(s) loaded", u32(m_profiles.size()));
    }
    if (ini.section_exist("wind_service") && ini.line_exist("wind_service", "z0"))
        m_now.roughness = clampr(ini.r_float("wind_service", "z0"), 0.001f, 2.f);
    if (ini.section_exist("clouds"))
    {
        if (ini.line_exist("clouds", "altitude"))
            m_now.cloud_altitude = clampr(ini.r_float("clouds", "altitude"), 200.f, 6000.f);
        if (ini.line_exist("clouds", "thickness"))
            m_now.cloud_thickness = clampr(ini.r_float("clouds", "thickness"), 50.f, 3000.f);
    }
}

void Wind::Seed(float seed)
{
    m_now.seed = seed < 0.f ? ::Random.randF(0.f, 4096.f) : seed;
    m_random = 0x9E3779B9u ^ u32(m_now.seed * 977.f);
    if (!m_random)
        m_random = 1;
}

void Wind::Reseed(float seed)
{
    Seed(seed);
    m_now.time = 0.f;
    m_tick = 0.f;
    for (Gust& g : m_gusts)
        g.used = false;
    // The state after a reseed is a function of the seed and the weather alone.
    m_now.field_ofs.set(0.f, 0.f);
    m_now.tree_phase = 0.f;
    m_now.cloud_run = 0.f;
    m_now.puddle_run_rain = 0.f;
    m_now.puddle_run_wind = 0.f;
    m_profile_smooth = -1.f;
    // The gustiness is a noise of the session on the device's clock: its mean stands for it until the next frame.
    m_gust = 0.5f;
    Tick(0.f);
    m_now.gust_smooth = m_now.gust;
    Msg("* [wind] reseeded: %.1f", m_now.seed);
}

// The weather's strength by its cycle's name, or the climate's; negative when neither says anything.
float Wind::Profile()
{
    // The climate's mean speed as the ceiling the ticks turn into m/s: 11 * base * (0.55 + 0.4 * base).
    if (m_drive.climate_ms >= 0.f)
        return clampr((-6.05f + std::sqrt(36.6f + 17.6f * m_drive.climate_ms)) / 8.8f, 0.f, 1.f);

    const shared_str& name = m_drive.cycle;
    if (!name.size())
        return -1.f;
    if (name != m_profile_of)
    {
        m_profile_of = name;
        const auto whole = std::find_if(m_profiles.begin(), m_profiles.end(), [&](const auto& p) { return p.first == name.c_str(); });
        const auto part = whole != m_profiles.end() ? whole :
            std::find_if(m_profiles.begin(), m_profiles.end(), [&](const auto& p) { return strstr(name.c_str(), p.first.c_str()); });
        m_profile = part != m_profiles.end() ? part->second : -1.f;
        if (ps_e_wind_dbg)
            Msg("* [wind] weather '%s' -> profile %.2f", name.c_str(), m_profile);
    }
    return m_profile;
}

void Wind::Tick(float delta)
{
    WindFrame& now = m_now;
    now.time += delta;
    const float t = now.time + now.seed;

    // The weather's ceiling. A cycle's name says how strong its wind is (the profile, eased over half a minute as the
    // cycles change), the keys' wind_velocity only shapes it over the day: the shipped cycles author 350 on a clear noon
    // and 400 in a storm. A weather with no profile - an effect, most likely - means its wind_velocity literally.
    // The rain is the floor under both.
    const float authored = powf(clampr(m_drive.velocity / 400.f, 0.f, 1.f), 0.8f);
    const float rains = 0.58f * clampr(m_drive.rain_density, 0.f, 1.f);
    const float profile = Profile();
    const float profile_target = std::max(profile, 0.f);
    if (m_profile_smooth < 0.f)
        m_profile_smooth = profile_target;
    m_profile_smooth += (profile_target - m_profile_smooth) * (1.f - expf(-delta / 12.f));
    float base;
    if (wind_settings.force >= 0.f)
        base = wind_settings.force;
    else if (m_drive.climate_ms >= 0.f)
        base = std::max(m_profile_smooth, rains);
    else if (profile >= 0.f)
        base = std::max(m_profile_smooth * (0.70f + 0.60f * authored), rains);
    else
        base = std::max(authored, rains);
    now.base = base;

    // Three scales of time that never fall together: a trend of minutes, waves of 14 s, and a fast layer that matters
    // where it spikes - rarely in a calm, often in a storm. The waves weigh the most: real turbulence pumps the speed
    // over tens of seconds while the heading wanders over minutes.
    const float n_trend = value_noise(t * (1.f / 170.f) + 3.7f);
    const float n_wave = value_noise(t * (1.f / 14.f) + 17.3f);
    const float n_fast = value_noise(t * (1.f / 5.5f) + 29.1f);
    const float gust_thr = 0.55f + 0.25f * (1.f - base);
    float gust_ev = clampr((n_fast - gust_thr) / std::max(1.f - gust_thr, 0.05f), 0.f, 1.f);

    // The discrete gusts: one in a couple of minutes on a calm day, several a minute in a storm, 3-10 s each, quicker to
    // hit than to let go; three may overlap.
    const float rate = (1.f / 150.f) + base * (1.f / 25.f); // per second
    if (Random() < rate * delta)
        for (Gust& g : m_gusts)
        {
            if (g.used)
                continue;
            g.used = true;
            g.start = now.time;
            g.duration = 3.f + 7.f * Random();
            g.amplitude = (0.25f + 0.35f * Random()) * (0.5f + base);
            break;
        }
    float events = 0.f;
    for (Gust& g : m_gusts)
    {
        if (!g.used)
            continue;
        const float u = (now.time - g.start) / g.duration;
        if (u >= 1.f)
        {
            g.used = false;
            continue;
        }
        const float phase = powf(clampr(u, 0.f, 1.f), 0.7f); // the peak at two fifths
        events += g.amplitude * (0.5f - 0.5f * cosf(phase * PI_MUL_2));
    }
    now.gust_event = clampr(events, 0.f, 1.f);
    gust_ev = clampr(gust_ev + now.gust_event, 0.f, 1.f);

    // A calm day swings between nothing and its own light ceiling, a storm between fresh and violent and never to a
    // calm; the average stays near the weather's strength.
    now.var = clampr(0.30f + 0.35f * base + n_trend * 0.35f + n_wave * 0.55f + gust_ev * 0.55f, 0.f, 1.35f + 0.15f * base);
    now.norm = clampr(base * now.var, 0.f, 1.25f);
    now.gust = clampr(0.5f * m_gust + n_wave * 0.25f + gust_ev * 0.75f, 0.f, 1.f);
    now.gust_smooth += (now.gust - now.gust_smooth) * (1.f - expf(-delta / 1.5f));

    // The heading: a drift of tens of degrees over ten minutes, as fronts turn the wind; a wander, broad in light air and
    // tight in a storm; a fine jitter. The keys' heading h points along (-sin h, 0, cos h), as Fvector::setHP does.
    const float drift = (value_noise(t * (1.f / 540.f) + 71.3f) * 2.f - 1.f) * deg2rad(70.f);
    const float wander = (value_noise(t * (1.f / 30.f) + 41.7f) * 2.f - 1.f) * deg2rad(35.f - 22.f * base) +
        (value_noise(t * (1.f / 8.f) + 53.9f) * 2.f - 1.f) * deg2rad(8.f);
    now.dir = -m_drive.direction + drift + wander;
    // In the northern hemisphere the wind turns clockwise with the height, by some 25 degrees at the clouds.
    now.dir_aloft = -m_drive.direction + drift + deg2rad(25.f);

    // The field of gusts rides downwind, faster in stronger weather, and wraps at its period.
    const float front_speed = 5.f + 9.f * base;
    constexpr float field_repeat = DA_WIND_CELL * DA_WIND_PERIOD;
    now.field_ofs.x = fmodf(now.field_ofs.x + _sin(now.dir) * front_speed * delta + field_repeat, field_repeat);
    now.field_ofs.y = fmodf(now.field_ofs.y + _cos(now.dir) * front_speed * delta + field_repeat, field_repeat);

    // Aloft: the surface layer's profile at the height of the clouds, held to 25 m/s - as a ratio it has no bound.
    now.aloft_ms = std::min(25.f, now.SpeedMs() * da_wind_profile(1500.f, now.roughness));
    now.cloud_run = fmodf(now.cloud_run + std::max(now.aloft_ms, 0.4f) * delta, 1.e6f);

    // (A whole number of the wave's periods.)
    now.tree_phase = fmodf(now.tree_phase + delta, 1024.f * PI_MUL_2);

    // The wrap is far out: the shader shifts along any direction, so no period of its noise fits, and one step of a
    // shapeless pattern in an hour and a half of rain is not seen.
    const float rain_k = clampr(m_drive.rain_density * 1.5f, 0.f, 1.f);
    constexpr float puddle_wrap = 16384.f;
    now.puddle_run_rain = fmodf(now.puddle_run_rain + delta * (rain_k * 2.2f) * 12.f, puddle_wrap);
    now.puddle_run_wind = fmodf(now.puddle_run_wind + delta * (0.05f + 0.75f * now.norm) * 12.f, puddle_wrap);
}

// The strongest of the surges the eye feels now; their push goes into the frame.
float Wind::FeelSurges()
{
    m_now.surge.set(0.f, 0.f, 0.f);
    float strongest = 0.f;
    for (LiveSurge& s : m_surges)
    {
        if (!s.used)
            continue;
        const float age = Device.fTimeGlobal - s.start;
        const float past = age - s.what.rise - s.what.hold;
        if (past >= s.what.fall)
        {
            s.used = false;
            continue;
        }
        if (s.what.radius > 0.f && s.what.pos.distance_to_sqr(Device.vCameraPosition) > _sqr(s.what.radius))
            continue;
        const float k = age < s.what.rise ? age / s.what.rise : (past > 0.f ? 1.f - past / s.what.fall : 1.f);
        strongest = std::max(strongest, clampr(s.what.strength, 0.f, 1.f) * k);
        m_now.surge.mad(s.what.direction, k);
    }
    return strongest;
}

void Wind::Update(const WindDrive& drive, float delta)
{
    m_gust_noise->SetFrequency(m_gust_rate * 0.03f);
    const float noise = clampr(m_gust_noise->GetContinious(Device.fTimeGlobal) + 0.5f, 0.f, 1.f);
    Step(drive, std::max(noise, FeelSurges()), delta);
}

void Wind::Step(const WindDrive& drive, float gust, float delta)
{
    m_drive = drive;
    m_gust = gust;
    m_now.frozen = wind_settings.frozen;

    // The noises are functions of a clock that starts at zero: the seed puts every session elsewhere in them.
    if (m_now.seed < 0.f)
    {
        float pinned = wind_settings.seed;
        if (pcstr p = strstr(Core.Params, "-wind_seed "))
            pinned = float(atof(p + 11));
        Seed(pinned);
        Msg("* [wind] seed %.1f%s", m_now.seed, pinned >= 0.f ? " (pinned)" : "");
        if (wind_settings.force >= 0.f)
            Msg("* [wind] force pinned at %.2f", wind_settings.force);
    }

    if (!m_now.frozen)
    {
        // A frame of more than eight ticks - a load - drops the rest of it: the wind is not wound forward.
        m_tick += delta;
        int steps = 0;
        for (; m_tick >= wind_tick && steps < 8; ++steps)
        {
            Tick(wind_tick);
            m_tick -= wind_tick;
        }
        if (steps == 8)
            m_tick = 0.f;
    }
    PackMotors();
    Debug();
}

//--------------------------------------------------------------------------------------------------------------------
// The local sources
//--------------------------------------------------------------------------------------------------------------------
Wind::Motor* Wind::FreeMotor()
{
    for (Motor& m : m_motors)
        if (!m.used)
            return &m;
    return nullptr;
}

Wind::Motor* Wind::OldestMotor(Kind kind)
{
    Motor* oldest = nullptr;
    for (Motor& m : m_motors)
        if (m.used && m.kind == kind && (!oldest || m.touched < oldest->touched))
            oldest = &m;
    return oldest;
}

void Wind::Press(const Fvector& pos, float radius, float strength, bool player)
{
    // One source for each walker: the one it stands on already, a free one while the walkers hold no more than their
    // share, else another walker's - one that only springs back first, then the farthest from the camera. Nearer by a
    // metre and a half at least, or two as far as each other would swap it every frame; the player takes any, and nobody
    // takes the player's.
    const Fvector& eye = Device.vCameraPosition;
    const float nearest = player ? -1.f : pos.distance_to(eye) + 1.5f;
    Motor* slot = nullptr;
    Motor* yields = nullptr;
    float yields_at = 0.f;
    u32 count = 0;
    for (Motor& m : m_motors)
    {
        if (!m.used || m.kind != Kind::press)
            continue;
        ++count;
        const bool released = m.released != 0.f;
        if (!slot && !released && m.pos.distance_to_sqr(pos) < 1.f)
            slot = &m;
        const float at = m.pos.distance_to(eye);
        if (at <= nearest || (m.player && !released))
            continue;
        const bool yields_released = yields && yields->released != 0.f;
        if (!yields || (released != yields_released ? released : at > yields_at))
        {
            yields = &m;
            yields_at = at;
        }
    }
    const bool stands_here = slot;
    if (!slot)
        slot = count < max_presses ? FreeMotor() : yields;
    if (!slot)
        return;

    if (stands_here)
    {
        const float dt = Device.fTimeGlobal - slot->touched;
        if (dt > EPS_S)
            slot->speed = slot->speed * 0.85f + slot->pos.distance_to(pos) / dt * 0.15f;
    }
    else
        slot->speed = 0.f;

    slot->used = true;
    slot->kind = Kind::press;
    slot->player = player;
    slot->pos = pos;
    slot->radius = radius;
    slot->strength = strength;
    slot->touched = Device.fTimeGlobal;
    slot->released = 0.f;
}

void Wind::Impulse(const Fvector& pos, float radius, float strength)
{
    // A blast takes a free source, a shot's, an older blast's, a walker's - who claims another the next frame.
    Motor* slot = FreeMotor();
    if (!slot)
        slot = OldestMotor(Kind::shot);
    if (!slot)
        slot = OldestMotor(Kind::impulse);
    if (!slot)
        slot = OldestMotor(Kind::press);
    if (!slot)
        return;

    slot->used = true;
    slot->kind = Kind::impulse;
    slot->pos = pos;
    // The ring reaches as far as the charge kills: the cube root law of blasts by the author's own number.
    slot->radius = clampr(radius, 3.f, 20.f);
    slot->slope = 0.f;
    slot->strength = strength;
    slot->touched = Device.fTimeGlobal;
    slot->released = 0.f;

    if (ps_e_wind_dbg)
        Msg("* [wind] blast motor: ring=%.0f s=%.2f at (%.0f, %.0f, %.0f)", slot->radius, strength, pos.x, pos.y, pos.z);
}

void Wind::Shot(const Fvector& pos, const Fvector& dir, float length, float strength)
{
    // A shot at the sky has no way over the ground.
    Fvector2 flat{dir.x, dir.z};
    const float flat_len = _sqrt(flat.x * flat.x + flat.y * flat.y);
    if (flat_len < 0.35f)
        return;
    const float slope = clampr(dir.y / flat_len, -0.45f, 0.95f);
    flat.x /= flat_len;
    flat.y /= flat_len;

    // A burst keeps one source: the next shot from the same place the same way renews it. A new one takes a free source
    // or the oldest shot's, never a blast's: a grenade's fragments fly the frame its ring is born.
    Motor* slot = nullptr;
    for (Motor& m : m_motors)
        if (m.used && m.kind == Kind::shot && m.pos.distance_to_sqr(pos) < 4.f && (m.dir.x * flat.x + m.dir.y * flat.y) > 0.9f)
        {
            slot = &m;
            break;
        }
    if (!slot)
        slot = FreeMotor();
    if (!slot)
        slot = OldestMotor(Kind::shot);
    if (!slot)
        return;

    slot->used = true;
    slot->kind = Kind::shot;
    slot->pos = pos;
    slot->dir = flat;
    slot->slope = slope;
    slot->radius = length;
    slot->strength = strength;
    slot->touched = Device.fTimeGlobal;
    slot->released = 0.f;
}

void Wind::Surge(const WindSurge& surge)
{
    LiveSurge* slot = nullptr;
    for (LiveSurge& s : m_surges)
    {
        if (!s.used)
        {
            slot = &s;
            break;
        }
        if (!slot || s.start < slot->start)
            slot = &s;
    }
    *slot = {surge, Device.fTimeGlobal, true};
}

// The sources as they are now, for the shaders: the live ones in the first rows, the shader walks only these.
void Wind::PackMotors()
{
    const float time = Device.fTimeGlobal;
    u32 row = 0;
    for (u32 i = 0; i < WindFrame::max_motors; ++i)
    {
        Motor& m = m_motors[i];
        const bool shot = m.kind == Kind::shot;
        float amp = 0.f, ring = 0.f, ring_width = 0.f;
        if (m.used && m.kind == Kind::impulse)
        {
            // The strength is the peak's: the shader takes its share by each root's own distance, so the source lives
            // until the last plant the ring reached has settled.
            const float age = time - m.touched;
            ring = blast_speed * age;
            ring_width = 1.0f + age * 1.5f;
            amp = m.strength;
            if (age > m.radius / blast_speed + 0.85f)
                m.used = false;
        }
        else if (m.used && shot)
        {
            amp = m.strength * expf(-(time - m.touched) * 6.5f);
            if (amp < 0.02f)
                m.used = false;
        }
        else if (m.used)
        {
            if (m.released == 0.f && time - m.touched > 0.15f)
                m.released = time;
            amp = m.strength;
            ring_width = m.radius * 0.55f;
            if (m.released != 0.f)
            {
                // The grass springs back over its rest and settles.
                const float age = time - m.released;
                amp *= cosf(age * 13.f) * expf(-age * 3.2f);
                if (age > 1.1f)
                    m.used = false;
            }
        }

        const bool press = m.used && m.kind == Kind::press;
        m_now.presses[i] = {m.pos, m.speed, press, press && m.released == 0.f};
        if (!m.used)
            continue;

        float* pos = m_now.motor_pos[row / 4].m[row % 4];
        float* par = m_now.motor_par[row / 4].m[row % 4];
        ++row;
        pos[0] = m.pos.x;
        pos[1] = m.pos.y;
        pos[2] = m.pos.z;
        pos[3] = m.radius;
        par[0] = amp;
        par[1] = shot ? m.dir.x : ring;
        par[2] = shot ? m.dir.y : std::max(ring_width, 0.05f);
        par[3] = shot ? 1.f + m.slope : (m.kind == Kind::impulse ? -1.f : 0.f);
    }
    m_now.motors = row;
    // A row past the live ones has no radius and no amplitude: the shaders of a fixed loop read it as empty.
    for (; row < WindFrame::max_motors; ++row)
    {
        m_now.motor_pos[row / 4].m[row % 4][3] = 0.f;
        m_now.motor_par[row / 4].m[row % 4][0] = 0.f;
    }
}

void Wind::Debug()
{
    if (!ps_e_wind_dbg)
        return;
    const float time = Device.fTimeGlobal;
    static float next_blast = 0.f;
    if (ps_e_wind_dbg > 1 && time >= next_blast)
    {
        next_blast = time + 5.f;
        Fvector p = Device.vCameraPosition;
        p.mad(Device.vCameraDirection, 10.f);
        p.y -= 1.5f;
        Impulse(p, 8.f, 1.15f);
        if (ps_e_wind_dbg > 2)
            for (u32 i = 0; i < 24; ++i)
            {
                const float a = float(i) * (PI_MUL_2 / 24.f);
                Shot(p, {_sin(a), -0.1f, _cos(a)}, 25.f, 0.5f);
            }
    }
    static float next_dump = 0.f;
    if (time >= next_dump)
    {
        next_dump = time + 2.f;
        const WindFrame& w = m_now;
        Msg("* [wind] vel=%.1f base=%.2f norm=%.2f (%.1f m/s) var=%.2f gust=%.2f ev=%.2f dir=%.0f deg "
            "aloft=%.1f m/s @%.0f deg | motors=%u rain=%.2f | t=%.1f",
            m_drive.velocity, w.base, w.norm, w.SpeedMs(), w.var, w.gust, w.gust_event, rad2deg(w.dir), w.aloft_ms,
            rad2deg(w.dir_aloft), w.motors, m_drive.rain_density, w.time);
    }
}
} // namespace env
