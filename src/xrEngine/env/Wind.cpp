// Copyright (c) 2026 Grizzly
// Released under the MIT licence, see License.txt

#include "stdafx.h"

#include "env/Wind.h"

#include "IGame_Level.h"
#include "perlin.h"
#include "xrCore/Tuning.h"

// The field of gusts and the shapes of the local sources, one text for the shaders and for the engine.
#include "../../../packaging/dead-air-x64/compatibility/gamedata/shaders/r3/da_wind_core.h"
#include "../../../packaging/dead-air-x64/compatibility/gamedata/shaders/r3/da_wind_source.h"

int ps_e_wind_dbg = 0;

namespace env
{
WindSettings wind_settings;

namespace
{
// What may be said of the ground and of the clouds, metres: here and in a dead_air_x64_wind.ltx.
constexpr Fvector2 roughness_bounds{0.001f, 2.f}, altitude_bounds{200.f, 6000.f}, thickness_bounds{50.f, 3000.f};

struct WindLaw
{
    float steps, usual_height, roughness, cloud_altitude, cloud_thickness;
    int most_steps;
    void Read(const Tuning::Section& in)
    {
        in(steps, "steps", 1.f, 1000.f);
        in(most_steps, "most_steps", 1, 1000);
        in(usual_height, "usual_height");
        in(roughness, "roughness", roughness_bounds.x, roughness_bounds.y);
        in(cloud_altitude, "cloud_altitude", altitude_bounds.x, altitude_bounds.y);
        in(cloud_thickness, "cloud_thickness", thickness_bounds.x, thickness_bounds.y);
    }
};
const Tuning::Table<WindLaw> g_wind{"engine_wind"};

struct WindStrength
{
    float gale_velocity, gale_curve, rain, profile_eases, profile_in_calm, profile_by_keys, strongest;
    void Read(const Tuning::Section& in)
    {
        in(gale_velocity, "gale_velocity", 1.f);
        in(gale_curve, "gale_curve", 0.01f);
        in(rain, "rain");
        in(profile_eases, "profile_eases", 0.001f);
        in(profile_in_calm, "profile_in_calm");
        in(profile_by_keys, "profile_by_keys");
        in(strongest, "strongest", 0.f);
    }
};
const Tuning::Table<WindStrength> g_wind_strength{"engine_wind_strength"};

struct WindSwing
{
    float trend_every, wave_every, spike_every, spikes_from, spikes_from_calm;
    float least, least_by_strength, trend, wave, gust, most, most_by_strength;
    void Read(const Tuning::Section& in)
    {
        in(trend_every, "trend_every", 0.01f);
        in(wave_every, "wave_every", 0.01f);
        in(spike_every, "spike_every", 0.01f);
        in(spikes_from, "spikes_from");
        in(spikes_from_calm, "spikes_from_calm");
        in(least, "least");
        in(least_by_strength, "least_by_strength");
        in(trend, "trend");
        in(wave, "wave");
        in(gust, "gust");
        in(most, "most", 0.f);
        in(most_by_strength, "most_by_strength", 0.f);
    }
};
const Tuning::Table<WindSwing> g_wind_swing{"engine_wind_swing"};

struct WindGusts
{
    float every, every_by_strength, height, height_spread, height_in_calm, rises_by;
    Fvector2 lasts;
    float weather, wave, gust, smooth;
    float noise_mean, noise_amplitude, noise_rate;
    int noise_octaves;
    void Read(const Tuning::Section& in)
    {
        in(every, "every", 0.01f);
        in(every_by_strength, "every_by_strength", 0.01f);
        in(lasts, "lasts", 0.01f, 3600.f);
        in(height, "height");
        in(height_spread, "height_spread");
        in(height_in_calm, "height_in_calm");
        in(rises_by, "rises_by", 0.01f);
        in(weather, "weather");
        in(wave, "wave");
        in(gust, "gust");
        in(smooth, "smooth", 0.001f);
        in(noise_mean, "noise_mean");
        in(noise_octaves, "noise_octaves", 1, 16);
        in(noise_amplitude, "noise_amplitude");
        in(noise_rate, "noise_rate");
    }
};
const Tuning::Table<WindGusts> g_wind_gusts{"engine_wind_gusts"};

struct WindHeading
{
    float drift_every, drift, wander_every, wander, wander_steadier, jitter_every, jitter, storm_rules, storm_steadies, aloft;
    void Read(const Tuning::Section& in)
    {
        in(drift_every, "drift_every", 0.01f);
        in(drift, "drift");
        in(wander_every, "wander_every", 0.01f);
        in(wander, "wander");
        in(wander_steadier, "wander_steadier");
        in(jitter_every, "jitter_every", 0.01f);
        in(jitter, "jitter");
        in(storm_rules, "storm_rules", 0.01f);
        in(storm_steadies, "storm_steadies");
        in(aloft, "aloft");
    }
};
const Tuning::Table<WindHeading> g_wind_heading{"engine_wind_heading"};

struct WindCarried
{
    float gusts, gusts_by_strength, aloft_height, aloft_most, aloft_least;
    float puddle_rain_full, puddle_rain, puddle_still, puddle_wind, puddle_scale;
    void Read(const Tuning::Section& in)
    {
        in(gusts, "gusts");
        in(gusts_by_strength, "gusts_by_strength");
        in(aloft_height, "aloft_height");
        in(aloft_most, "aloft_most");
        in(aloft_least, "aloft_least");
        in(puddle_rain_full, "puddle_rain_full");
        in(puddle_rain, "puddle_rain");
        in(puddle_still, "puddle_still");
        in(puddle_wind, "puddle_wind");
        in(puddle_scale, "puddle_scale");
    }
};
const Tuning::Table<WindCarried> g_wind_carried{"engine_wind_carried"};

struct WindWalkers
{
    u32 most;
    float widest, wash_rises, nearer_by, same_place, speed_kept, speed_new, gone_after;
    float width, least_width, springs, springs_fade, springs_last;
    void Read(const Tuning::Section& in)
    {
        in(most, "most", 0, WindFrame::max_motors);
        in(widest, "widest");
        in(wash_rises, "wash_rises", 0.f);
        in(nearer_by, "nearer_by");
        in(same_place, "same_place");
        in(speed_kept, "speed_kept");
        in(speed_new, "speed_new");
        in(gone_after, "gone_after");
        in(width, "width");
        in(least_width, "least_width", 0.001f);
        in(springs, "springs");
        in(springs_fade, "springs_fade");
        in(springs_last, "springs_last");
    }
};
const Tuning::Table<WindWalkers> g_wind_walkers{"engine_wind_walkers"};

struct WindShots
{
    float flattest, same_place, same_way, fades, gone, shakes_under, shakes_fade;
    Fvector2 slope;
    void Read(const Tuning::Section& in)
    {
        in(flattest, "flattest", 0.001f, 1.f);
        in(slope, "slope", -100.f, 100.f);
        in(same_place, "same_place");
        in(same_way, "same_way");
        in(fades, "fades");
        in(gone, "gone");
        in(shakes_under, "shakes_under");
        in(shakes_fade, "shakes_fade", 0.001f);
    }
};
const Tuning::Table<WindShots> g_wind_shots{"engine_wind_shots"};

struct WindBlast
{
    Fvector2 reach;
    void Read(const Tuning::Section& in) { in(reach, "reach", 0.1f, 1000.f); }
};
const Tuning::Table<WindBlast> g_wind_blast{"engine_wind_blast"};

// What wind_dbg does to the wind for whoever looks at it.
struct WindTrial
{
    float every, ahead, lower, radius, strength, shot_falls, shot_length, shot_strength, told_every;
    u32 shots;
    void Read(const Tuning::Section& in)
    {
        in(every, "every");
        in(ahead, "ahead");
        in(lower, "lower");
        in(radius, "radius");
        in(strength, "strength");
        in(shots, "shots");
        in(shot_falls, "shot_falls");
        in(shot_length, "shot_length");
        in(shot_strength, "shot_strength");
        in(told_every, "told_every");
    }
};
const Tuning::Table<WindTrial> g_wind_trial{"engine_wind_trial"};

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

// A mean speed at 10 m as the ceiling the ticks turn into metres a second: 11 * base * (0.55 + 0.4 * base).
float ceiling_of(float ms) { return clampr((-6.05f + std::sqrt(36.6f + 17.6f * ms)) / 8.8f, 0.f, 1.f); }

struct MotorRow
{
    const float* pos;
    const float* par;
    bool shot() const { return par[3] > 0.5f; }
    bool live() const { return pos[3] > 0.f && _abs(par[0]) > 0.001f; }
};
MotorRow row_of(const WindFrame& wind, u32 i) { return {wind.motor_pos[i / 4][i % 4], wind.motor_par[i / 4][i % 4]}; }
} // namespace

float UsualHeight() { return g_wind->usual_height; }

//--------------------------------------------------------------------------------------------------------------------
// The questions
//--------------------------------------------------------------------------------------------------------------------
float WindFrame::SpeedMs() const { return norm * DA_WIND_MS_PER_NORM; }
float WindFrame::GustAt(float x, float z) const { return da_wind_field_gust(x, z, field_ofs.x, field_ofs.y); }
float WindFrame::DeviationAt(float x, float z) const { return da_wind_field_dev(x, z, field_ofs.x, field_ofs.y); }
float WindFrame::FieldAt(float x, float z) const { return da_wind_field_amp(GustAt(x, z)); }

Fvector WindFrame::TouchPushAt(const Fvector& p) const
{
    // The shader's da_wind_motors_bend with its direction: a walker pushes out from himself, a shot drags along its way.
    Fvector out{0.f, 0.f, 0.f};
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
            const float dy = m.pos[1] + (m.par[3] - 1.f) * along - p.y;
            const float dist3 = _sqrt(dist * dist + dy * dy);
            if (dist3 > 0.45f)
                continue;
            const float t = dist3 * (1.f / 0.16f);
            const float w = expf(-t * t) * m.par[0] * DA_WS_SPEED;
            out.x += m.par[1] * w;
            out.z += m.par[2] * w;
            continue;
        }
        const float dist = _sqrt(dx * dx + dz * dz);
        if (dist > m.pos[3] + m.par[2] * 2.f || dist < 0.001f)
            continue;
        const float t = dist / m.par[2];
        const float k = expf(-t * t) * m.par[0] * DA_WS_SPEED / dist;
        out.x += dx * k;
        out.z += dz * k;
    }
    return out;
}

float WindFrame::ShakeAt(const Fvector& p) const
{
    const WindShots& shots = *g_wind_shots;
    // The shader's gates of height and distance kept, so what is heard is what is seen to bend.
    float total = sources.PushAt(p).magnitude();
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
            total += _abs(m.par[0]) * expf(-t * t) * clampr(1.f - (trace_y - p.y - shots.shakes_under) / shots.shakes_fade, 0.f, 1.f);
            continue;
        }
        const float dist = _sqrt(dx * dx + dz * dz);
        if (dist > m.pos[3] + m.par[2] * 2.f)
            continue;
        const float t = dist / m.par[2];
        total += _abs(m.par[0]) * expf(-t * t);
    }
    return total;
}

float WindFrame::Swing() const { return da_wind_dev_angle(1.f, norm); }

Fvector WindFrame::SteadyBreeze(float height_above_ground) const
{
    const float speed = SpeedMs() * da_wind_profile(height_above_ground, roughness);
    return Fvector{_sin(dir) * speed, 0.f, _cos(dir) * speed}.mad(surge, DA_WS_SPEED);
}

Fvector WindFrame::BreezeAt(const Fvector& pos, float height_above_ground) const
{
    const float heading = dir + da_wind_dev_angle(DeviationAt(pos.x, pos.z), norm);
    const float speed = SpeedMs() * FieldAt(pos.x, pos.z) * da_wind_profile(height_above_ground, roughness);
    Fvector v;
    v.set(_sin(heading) * speed, 0.f, _cos(heading) * speed);
    v.mad(surge, DA_WS_SPEED);
    return v;
}

float WindFrame::StrongestBreeze(float height_above_ground) const
{
    return SpeedMs() * da_wind_field_amp(1.f) * da_wind_profile(height_above_ground, roughness) +
        surge.magnitude() * DA_WS_SPEED;
}

Fvector WindFrame::StirAt(const Fvector& pos, float sky) const { return sources.PushAt(pos, sky).mul(DA_WS_SPEED); }

Fvector WindFrame::At(const Fvector& pos, float height_above_ground) const
{
    return BreezeAt(pos, height_above_ground).add(StirAt(pos)).add(TouchPushAt(pos));
}

//--------------------------------------------------------------------------------------------------------------------
// The service
//--------------------------------------------------------------------------------------------------------------------
WindFrame StillAir()
{
    WindFrame still;
    still.roughness = g_wind->roughness;
    still.cloud_altitude = g_wind->cloud_altitude;
    still.cloud_thickness = g_wind->cloud_thickness;
    return still;
}

Wind::Wind() : m_gust_noise(xr_make_unique<CPerlinNoise1D>(::Random.randI(0, 0xffff)))
{
    m_gust_noise->SetOctaves(g_wind_gusts->noise_octaves);
    m_gust_noise->SetAmplitude(g_wind_gusts->noise_amplitude);
    m_gust = g_wind_gusts->noise_mean;
    m_now = StillAir();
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
        m_now.roughness = clampr(ini.r_float("wind_service", "z0"), roughness_bounds.x, roughness_bounds.y);
    if (ini.section_exist("clouds"))
    {
        if (ini.line_exist("clouds", "altitude"))
            m_now.cloud_altitude = clampr(ini.r_float("clouds", "altitude"), altitude_bounds.x, altitude_bounds.y);
        if (ini.line_exist("clouds", "thickness"))
            m_now.cloud_thickness = clampr(ini.r_float("clouds", "thickness"), thickness_bounds.x, thickness_bounds.y);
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
    SetDeck({0.f, 0.f});
    m_now.puddle_run_rain = 0.f;
    m_now.puddle_run_wind = 0.f;
    m_profile_smooth = -1.f;
    // The gustiness is a noise of the session on the device's clock: its mean stands for it until the next frame.
    m_gust = g_wind_gusts->noise_mean;
    Tick(0.f);
    m_now.gust_smooth = m_now.gust;
    Msg("* [wind] reseeded: %.1f", m_now.seed);
}

// The weather's strength by its cycle's name, or the climate's; negative when neither says anything.
float Wind::Profile()
{
    if (m_drive.climate_ms >= 0.f)
        return ceiling_of(m_drive.climate_ms);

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
    const WindStrength& strength = *g_wind_strength;
    const WindSwing& swing = *g_wind_swing;
    const WindGusts& gusts = *g_wind_gusts;
    const WindHeading& turn = *g_wind_heading;
    const WindCarried& carried = *g_wind_carried;
    WindFrame& now = m_now;
    now.time += delta;
    const float t = now.time + now.seed;

    // The weather's ceiling. A cycle's name says how strong its wind is (the profile, eased over half a minute as the
    // cycles change), the keys' wind_velocity only shapes it over the day: the shipped cycles author 350 on a clear noon
    // and 400 in a storm. A weather with no profile - an effect, most likely - means its wind_velocity literally.
    // The rain is the floor under both.
    const float authored = powf(clampr(m_drive.velocity / strength.gale_velocity, 0.f, 1.f), strength.gale_curve);
    const float rains = strength.rain * clampr(m_drive.rain_density, 0.f, 1.f);
    const float profile = Profile();
    const float profile_target = std::max(profile, 0.f);
    if (m_profile_smooth < 0.f)
        m_profile_smooth = profile_target;
    m_profile_smooth += (profile_target - m_profile_smooth) * (1.f - expf(-delta / strength.profile_eases));
    float base;
    if (wind_settings.force >= 0.f)
        base = wind_settings.force;
    else if (m_drive.climate_ms >= 0.f)
        base = std::max(m_profile_smooth, rains);
    else if (profile >= 0.f)
        base = std::max(m_profile_smooth * (strength.profile_in_calm + strength.profile_by_keys * authored), rains);
    else
        base = std::max(authored, rains);
    if (wind_settings.force < 0.f && m_drive.storm_ms > 0.f)
        base = std::max(base, ceiling_of(m_drive.storm_ms));
    now.base = base;

    // Three scales of time that never fall together: a trend of minutes, waves of seconds, and a fast layer that matters
    // where it spikes - rarely in a calm, often in a storm. The waves weigh the most: real turbulence pumps the speed
    // over tens of seconds while the heading wanders over minutes.
    const float n_trend = value_noise(t * (1.f / swing.trend_every) + 3.7f);
    const float n_wave = value_noise(t * (1.f / swing.wave_every) + 17.3f);
    const float n_fast = value_noise(t * (1.f / swing.spike_every) + 29.1f);
    const float gust_thr = swing.spikes_from + swing.spikes_from_calm * (1.f - base);
    float gust_ev = clampr((n_fast - gust_thr) / std::max(1.f - gust_thr, 0.05f), 0.f, 1.f);

    // The discrete gusts: one in a couple of minutes on a calm day, several a minute in a storm, quicker to hit than to let
    // go; three may overlap.
    const float rate = (1.f / gusts.every) + base * (1.f / gusts.every_by_strength); // per second
    if (Random() < rate * delta)
        for (Gust& g : m_gusts)
        {
            if (g.used)
                continue;
            g.used = true;
            g.start = now.time;
            g.duration = gusts.lasts.x + (gusts.lasts.y - gusts.lasts.x) * Random();
            g.amplitude = (gusts.height + gusts.height_spread * Random()) * (gusts.height_in_calm + base);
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
        const float phase = powf(clampr(u, 0.f, 1.f), gusts.rises_by);
        events += g.amplitude * (0.5f - 0.5f * cosf(phase * PI_MUL_2));
    }
    now.gust_event = clampr(events, 0.f, 1.f);
    gust_ev = clampr(gust_ev + now.gust_event, 0.f, 1.f);

    // A calm day swings between nothing and its own light ceiling, a storm between fresh and violent and never to a
    // calm; the average stays near the weather's strength.
    now.var = clampr(swing.least + swing.least_by_strength * base + n_trend * swing.trend + n_wave * swing.wave + gust_ev * swing.gust,
        0.f, swing.most + swing.most_by_strength * base);
    now.norm = clampr(base * now.var, 0.f, strength.strongest);
    now.gust = clampr(gusts.weather * m_gust + n_wave * gusts.wave + gust_ev * gusts.gust, 0.f, 1.f);
    now.gust_smooth += (now.gust - now.gust_smooth) * (1.f - expf(-delta / gusts.smooth));

    // The heading: a drift of tens of degrees over ten minutes, as fronts turn the wind; a wander, broad in light air and
    // tight in a storm; a fine jitter. The keys' heading h points along (-sin h, 0, cos h), as Fvector::setHP does.
    float drift = (value_noise(t * (1.f / turn.drift_every) + 71.3f) * 2.f - 1.f) * deg2rad(turn.drift);
    const float wander = (value_noise(t * (1.f / turn.wander_every) + 41.7f) * 2.f - 1.f) * deg2rad(turn.wander - turn.wander_steadier * base) +
        (value_noise(t * (1.f / turn.jitter_every) + 53.9f) * 2.f - 1.f) * deg2rad(turn.jitter);
    float heading = -m_drive.direction;
    // A storm turns it into its own way.
    if (const float share = std::min(m_drive.storm_ms * (1.f / turn.storm_rules), 1.f); share > 0.f)
    {
        heading += share * angle_normalize_signed(atan2f(m_drive.storm_way.x, m_drive.storm_way.y) - heading);
        drift *= 1.f - turn.storm_steadies * share;
    }
    now.dir = heading + drift + wander;
    // In the northern hemisphere the wind turns clockwise with the height.
    now.dir_aloft = heading + drift + deg2rad(turn.aloft);

    // The field of gusts rides downwind, faster in stronger weather, and wraps at its period.
    const float front_speed = carried.gusts + carried.gusts_by_strength * base;
    constexpr float field_repeat = DA_WIND_CELL * DA_WIND_PERIOD;
    now.field_ofs.x = fmodf(now.field_ofs.x + _sin(now.dir) * front_speed * delta + field_repeat, field_repeat);
    now.field_ofs.y = fmodf(now.field_ofs.y + _cos(now.dir) * front_speed * delta + field_repeat, field_repeat);

    // Aloft: the surface layer's profile at the height of the clouds, held - as a ratio it has no bound.
    now.aloft_ms = std::min(carried.aloft_most, now.SpeedMs() * da_wind_profile(carried.aloft_height, now.roughness));
    const float deck_step = std::max(now.aloft_ms, carried.aloft_least) * delta;
    m_deck[0] = std::fmod(m_deck[0] + double(_sin(now.dir_aloft) * deck_step), 1.e6);
    m_deck[1] = std::fmod(m_deck[1] + double(_cos(now.dir_aloft) * deck_step), 1.e6);
    now.cloud_ofs.set(float(m_deck[0]), float(m_deck[1]));

    // (A whole number of the wave's periods.)
    now.tree_phase = fmodf(now.tree_phase + delta, 1024.f * PI_MUL_2);

    // The wrap is far out: the shader shifts along any direction, so no period of its noise fits, and one step of a
    // shapeless pattern in an hour and a half of rain is not seen.
    const float rain_k = clampr(m_drive.rain_density * carried.puddle_rain_full, 0.f, 1.f);
    constexpr float puddle_wrap = 16384.f;
    now.puddle_run_rain = fmodf(now.puddle_run_rain + delta * (rain_k * carried.puddle_rain) * carried.puddle_scale, puddle_wrap);
    now.puddle_run_wind =
        fmodf(now.puddle_run_wind + delta * (carried.puddle_still + carried.puddle_wind * now.norm) * carried.puddle_scale, puddle_wrap);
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
        const float strength = clampr(s.what.strength, 0.f, 1.f) * k;
        strongest = std::max(strongest, strength);
        m_now.surge.mad(s.what.direction, strength);
    }
    return strongest;
}

void Wind::Update(const WindDrive& drive, float delta)
{
    m_gust_noise->SetFrequency(m_gust_rate * g_wind_gusts->noise_rate);
    const float noise = clampr(m_gust_noise->GetContinious(Device.fTimeGlobal) + g_wind_gusts->noise_mean, 0.f, 1.f);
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
        // A frame of more ticks than it may have - a load - drops the rest of it: the wind is not wound forward.
        const float tick = 1.f / g_wind->steps;
        const int most_steps = g_wind->most_steps;
        m_tick += delta;
        int steps = 0;
        for (; m_tick >= tick && steps < most_steps; ++steps)
        {
            Tick(tick);
            m_tick -= tick;
        }
        if (steps == most_steps)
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
    const WindWalkers& walkers = *g_wind_walkers;
    // Wider than any body: the wash of something great, which the plants' field carries.
    if (radius > walkers.widest)
    {
        WindSource push;
        push.shape = WindSource::Shape::push;
        push.pos = pos;
        push.radius = radius;
        push.strength = strength;
        push.rise = push.fall = walkers.wash_rises;
        m_sources.Hold(0, push);
        return;
    }

    // One source for each walker: the one it stands on already, a free one while the walkers hold no more than their
    // share, else another walker's - one that only springs back first, then the farthest from the camera. Nearer by some
    // way, or two as far as each other would swap it every frame; the player takes any, and nobody takes the player's.
    const Fvector& eye = Device.vCameraPosition;
    const float nearest = player ? -1.f : pos.distance_to(eye) + walkers.nearer_by;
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
        if (!slot && !released && m.pos.distance_to_sqr(pos) < _sqr(walkers.same_place))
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
        slot = count < walkers.most ? FreeMotor() : yields;
    if (!slot)
        return;

    if (stands_here)
    {
        const float dt = Device.fTimeGlobal - slot->touched;
        if (dt > EPS_S)
            slot->speed = slot->speed * walkers.speed_kept + slot->pos.distance_to(pos) / dt * walkers.speed_new;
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
    WindSource blast;
    blast.shape = WindSource::Shape::blast;
    blast.pos = pos;
    // The front reaches as far as the charge kills: the cube root law of blasts by the author's own number.
    blast.radius = clampr(radius, g_wind_blast->reach.x, g_wind_blast->reach.y);
    blast.strength = strength;
    m_sources.Submit(blast);

    if (ps_e_wind_dbg)
        Msg("* [wind] blast: reach=%.0f s=%.2f at (%.0f, %.0f, %.0f)", blast.radius, strength, pos.x, pos.y, pos.z);
}

void Wind::Shot(const Fvector& pos, const Fvector& dir, float length, float strength)
{
    const WindShots& shots = *g_wind_shots;
    // A shot at the sky has no way over the ground.
    Fvector2 flat{dir.x, dir.z};
    const float flat_len = _sqrt(flat.x * flat.x + flat.y * flat.y);
    if (flat_len < shots.flattest)
        return;
    const float slope = clampr(dir.y / flat_len, shots.slope.x, shots.slope.y);
    flat.x /= flat_len;
    flat.y /= flat_len;

    // A burst keeps one source: the next shot from the same place the same way renews it. A new one takes a free source
    // or the oldest shot's.
    Motor* slot = nullptr;
    for (Motor& m : m_motors)
        if (m.used && m.kind == Kind::shot && m.pos.distance_to_sqr(pos) < _sqr(shots.same_place) &&
            (m.dir.x * flat.x + m.dir.y * flat.y) > shots.same_way)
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
    const WindWalkers& walkers = *g_wind_walkers;
    const WindShots& shots = *g_wind_shots;
    const float time = Device.fTimeGlobal;
    m_sources.Pack(time, Device.vCameraPosition, m_now.sources);
    u32 row = 0;
    for (u32 i = 0; i < WindFrame::max_motors; ++i)
    {
        Motor& m = m_motors[i];
        const bool shot = m.kind == Kind::shot;
        float amp = 0.f, width = 0.f;
        if (m.used && shot)
        {
            amp = m.strength * expf(-(time - m.touched) * shots.fades);
            if (amp < shots.gone)
                m.used = false;
        }
        else if (m.used)
        {
            if (m.released == 0.f && time - m.touched > walkers.gone_after)
                m.released = time;
            amp = m.strength;
            width = m.radius * walkers.width;
            if (m.released != 0.f)
            {
                // The grass springs back over its rest and settles.
                const float age = time - m.released;
                amp *= cosf(age * walkers.springs) * expf(-age * walkers.springs_fade);
                if (age > walkers.springs_last)
                    m.used = false;
            }
        }

        const bool press = m.used && m.kind == Kind::press;
        m_now.presses[i] = {m.pos, m.speed, press, press && m.released == 0.f};
        if (!m.used)
            continue;

        float* pos = m_now.motor_pos[row / 4][row % 4];
        float* par = m_now.motor_par[row / 4][row % 4];
        ++row;
        pos[0] = m.pos.x;
        pos[1] = m.pos.y;
        pos[2] = m.pos.z;
        pos[3] = m.radius;
        par[0] = amp;
        par[1] = shot ? m.dir.x : 0.f;
        par[2] = shot ? m.dir.y : std::max(width, walkers.least_width);
        par[3] = shot ? 1.f + m.slope : 0.f;
    }
    m_now.motors = row;
    // A row past the live ones has no radius and no amplitude: the shaders of a fixed loop read it as empty.
    for (; row < WindFrame::max_motors; ++row)
    {
        m_now.motor_pos[row / 4][row % 4][3] = 0.f;
        m_now.motor_par[row / 4][row % 4][0] = 0.f;
    }
}

void Wind::Debug()
{
    if (!ps_e_wind_dbg)
        return;
    const WindTrial& trial = *g_wind_trial;
    const float time = Device.fTimeGlobal;
    static float next_blast = 0.f;
    if (ps_e_wind_dbg > 1 && time >= next_blast)
    {
        next_blast = time + trial.every;
        Fvector p = Device.vCameraPosition;
        p.mad(Device.vCameraDirection, trial.ahead);
        p.y -= trial.lower;
        Impulse(p, trial.radius, trial.strength);
        if (ps_e_wind_dbg > 2)
            for (u32 i = 0; i < trial.shots; ++i)
            {
                const float a = float(i) * (PI_MUL_2 / float(trial.shots));
                Shot(p, {_sin(a), -trial.shot_falls, _cos(a)}, trial.shot_length, trial.shot_strength);
            }
    }
    static float next_dump = 0.f;
    if (time >= next_dump)
    {
        next_dump = time + trial.told_every;
        const WindFrame& w = m_now;
        Msg("* [wind] vel=%.1f base=%.2f norm=%.2f (%.1f m/s) var=%.2f gust=%.2f ev=%.2f dir=%.0f deg "
            "aloft=%.1f m/s @%.0f deg | touches=%u sources=%u rain=%.2f | t=%.1f",
            m_drive.velocity, w.base, w.norm, w.SpeedMs(), w.var, w.gust, w.gust_event, rad2deg(w.dir), w.aloft_ms,
            rad2deg(w.dir_aloft), w.motors, u32(w.sources.rows.size()), m_drive.rain_density, w.time);
    }
}
} // namespace env
