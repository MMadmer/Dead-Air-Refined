// Copyright (c) 2026 Grizzly
// Released under the MIT licence, see License.txt
//
// The world side of the season snow (docs/dead-air/WINTER.md): the level's baked snow field, the snow
// constants of every frame evaluated from dead_air_x64_seasons.ltx at the season day, the deformer
// stamps of the frame, and the precipitation phase - the weather says how much falls, the season and
// the air temperature say what falls.

#include "stdafx.h"
#include "da_snow_field.h"
#include "da_season_keys.h"
#include "da_climate.h"
#include "Environment.h"
#include "IGame_Level.h"
#include "IGame_Persistent.h"
#include "XR_IOConsole.h"
#include "xr_ioc_cmd.h"

#include <array>
#include <atomic>
#include <limits>
#include <mutex>
#include <shared_mutex>

namespace
{
// How the snow lies, changes and is drawn over what the keys of the season say (configs\engine\climate.ltx).
struct SnowPicture
{
    float fullest_day, first_day, bare_day, melting_until;
    std::array<float, da_snow_classes> fresh_share;
    float fresh_whitens, soaking_melt, blizzard_fills, held_by_ice, drift_mean;
    Fvector2 whole_cover, thaw;
    float renewed_by, ages_in, crust_lasts, soaking_rain, soak_dries, longest_skip;

    void Read(const Tuning::Section& in)
    {
        in(fullest_day, "fullest_day");
        in(first_day, "first_day");
        in(bare_day, "bare_day");
        in(melting_until, "melting_until");
        in(fresh_share, "fresh_share");
        in(fresh_whitens, "fresh_whitens", EPS);
        in(soaking_melt, "soaking_melt", EPS);
        in(blizzard_fills, "blizzard_fills");
        in(held_by_ice, "held_by_ice", EPS);
        in(drift_mean, "drift_mean");
        in(whole_cover, "whole_cover");
        in(thaw, "thaw");
        in(renewed_by, "renewed_by", EPS);
        in(ages_in, "ages_in", EPS);
        in(crust_lasts, "crust_lasts", EPS);
        in(soaking_rain, "soaking_rain");
        in(soak_dries, "soak_dries");
        in(longest_skip, "longest_skip", 0.f);
    }
};
const Tuning::Table<SnowPicture> g_snow_picture{"engine_climate_snow_picture"};

// Hoarfrost and dew on what grows.
struct FrostAndDew
{
    Fvector2 night, day;
    float frost_from, frost_full, dew_full, frost_forms, frost_goes, dew_forms;

    void Read(const Tuning::Section& in)
    {
        in(night, "night");
        in(day, "day");
        in(frost_from, "frost_from");
        in(frost_full, "frost_full", EPS);
        in(dew_full, "dew_full", EPS);
        in(frost_forms, "frost_forms", EPS);
        in(frost_goes, "frost_goes", EPS);
        in(dew_forms, "dew_forms", EPS);
    }
};
const Tuning::Table<FrostAndDew> g_frost{"engine_climate_frost"};

// Most stamps a frame keeps; past it the frame is a pathological crowd and the rest wait a frame.
constexpr size_t stamps_max = 4096;

float srgb_to_linear(float c)
{
    return c <= 0.04045f ? c / 12.92f : std::pow((c + 0.055f) / 1.055f, 2.4f);
}

// Every curve of the keys with its section and its line in dead_air_x64_seasons.ltx.
template <typename Action>
void each_curve(SSnowKeys& k, const Action& action)
{
    action("snow_keys", "cover_open", k.targets.cover[da_snow_open]);
    action("snow_keys", "cover_trees", k.targets.cover[da_snow_trees]);
    action("snow_keys", "cover_road", k.targets.cover[da_snow_road]);
    action("snow_keys", "cover_drift", k.targets.cover[da_snow_drift]);
    action("snow_keys", "depth_open", k.targets.depth[da_snow_open]);
    action("snow_keys", "depth_trees", k.targets.depth[da_snow_trees]);
    action("snow_keys", "depth_road", k.targets.depth[da_snow_road]);
    action("snow_keys", "depth_drift", k.targets.depth[da_snow_drift]);
    action("snow_keys", "state_fresh", k.state[0]);
    action("snow_keys", "state_settled", k.state[1]);
    action("snow_keys", "state_old", k.state[2]);
    action("snow_keys", "state_wet", k.state[3]);
    action("snow_keys", "age", k.age);
    action("snow_keys", "crust", k.crust);
    action("snow_keys", "wet", k.wet);
    action("snow_keys", "drift", k.drift);
    action("snow_keys", "comp_road", k.comp_road);
    action("snow_keys", "rho_open", k.rho_open);
    action("snow_keys", "rho_road", k.rho_road);
    action("snow_keys", "dirt_road", k.dirt_road);
    action("snow_keys", "litter_trees", k.litter_trees);
    action("precip_keys", "snow", k.p_snow);
    action("precip_keys", "mixed", k.p_mixed);
    action("precip_keys", "rain", k.p_rain);
    action("precip_keys", "snowfall_share", k.snowfall_share);
    action("precip_keys", "p_precip", k.p_precip);
    action("precip_keys", "thunder_weight", k.thunder);
    action("precip_keys", "glaze", k.glaze);
    action("precip_keys", "frost_night", k.frost_night);
    action("precip_keys", "t_mean", k.t_mean);
    action("precip_keys", "t_sigma", k.t_sigma);
    action("precip_keys", "t_range", k.t_range);
    action("ice_keys", "still", k.ice_still);
    action("ice_keys", "flowing", k.ice_flowing);
    action("ice_keys", "snow_cover_on_ice", k.ice_snow_cover);
    action("ice_keys", "snow_depth_on_ice", k.ice_snow_depth);
}

constexpr pcstr albedo_lines[3] = {"albedo_open", "albedo_road", "albedo_trees"};

constexpr std::pair<pcstr, float SSnowKeys::*> precip_floats[] = {{"t_mean_a", &SSnowKeys::t_a},
    {"t_mean_b", &SSnowKeys::t_b}, {"t_mean_phase", &SSnowKeys::t_phase}, {"ts", &SSnowKeys::ts}, {"tl", &SSnowKeys::tl},
    {"w", &SSnowKeys::tw}, {"t_precip_bias", &SSnowKeys::t_precip_bias}, {"t_precip_sigma", &SSnowKeys::t_precip_sigma}};

// "#RRGGBB" on the 15th of every month.
void read_months(const Tuning::Section& in, pcstr line, SColourCurve& curve)
{
    std::array<xr_string, 12> values;
    in(values, line);
    for (int ch = 0; ch < 3; ++ch)
    {
        curve.ch[ch].clear();
        for (size_t month = 0; month < values.size(); ++month)
        {
            const u32 rgb = values[month].empty() ? 0 : u32(strtoul(values[month].c_str() + 1, nullptr, 16));
            curve.ch[ch].add(da_season_key_day[month], srgb_to_linear(float((rgb >> (16 - 8 * ch)) & 0xff) / 255.f));
        }
    }
}

// What stands for a line that dead_air_x64_seasons.ltx does not have (configs\engine\seasons.ltx).
struct SilentKeys
{
    SSnowKeys keys;
    float no_snow_until;

    void Read(const Tuning::Section& in)
    {
        each_curve(keys, [&](pcstr, const pcstr line, DaSeasonCurve& curve) { da_read_months(in, line, curve); });
        for (size_t i = 0; i < std::size(albedo_lines); ++i)
            read_months(in, albedo_lines[i], keys.albedo[i]);
        for (const auto& [line, member] : precip_floats)
            in(keys.*member, line);
        in(keys.targets.cap, "cap");
        Fvector2 snow_only{};
        in(snow_only, "snow_only");
        keys.snow_from = snow_only.x;
        keys.snow_to = snow_only.y;
        in(no_snow_until, "no_snow_until");
    }
};
const Tuning::Table<SilentKeys> g_silent_keys{"engine_season_keys"};

// The tables of a file without its own: no snow before the first of it, and a winter whole from its first day to its last.
SSnowKeys silent_keys()
{
    SSnowKeys k = g_silent_keys->keys;
    for (u32 c = 0; c < da_snow_classes; ++c)
    {
        k.targets.cover[c].add(g_silent_keys->no_snow_until, 0.f);
        k.targets.depth[c].add(g_silent_keys->no_snow_until, 0.f);
    }
    for (const float day : {k.snow_from, k.snow_to})
    {
        k.targets.cover[da_snow_open].add(day, g_da_winter->cover_open);
        k.targets.cover[da_snow_road].add(day, 1.f);
    }
    return k;
}

// "day:value, day:value, ..." -> a curve. False (and the built-in kept) when the line is absent or holds no key.
bool read_curve(const CInifile& ini, pcstr sect, pcstr line, DaSeasonCurve& out)
{
    if (!ini.line_exist(sect, line))
        return false;
    pcstr src = ini.r_string(sect, line);
    DaSeasonCurve c;
    const int n = _GetItemCount(src, ',');
    for (int i = 0; i < n; ++i)
    {
        string128 item;
        _GetItem(src, i, item, ',');
        float d, v;
        if (scan(item, d, " :", v) == 2 && _valid(d) && _valid(v))
            c.add(d, v);
    }
    if (!c.n)
    {
        Msg("! [snow] [%s] %s: no 'day:value' key, the built-in curve stays", sect, line);
        return false;
    }
    out = c;
    return true;
}

// "day:#RRGGBB, ..." (sRGB of the dry albedo) -> three LINEAR curves.
bool read_colour(const CInifile& ini, pcstr sect, pcstr line, SColourCurve& out)
{
    if (!ini.line_exist(sect, line))
        return false;
    pcstr src = ini.r_string(sect, line);
    SColourCurve c;
    const int n = _GetItemCount(src, ',');
    for (int i = 0; i < n; ++i)
    {
        string128 item;
        _GetItem(src, i, item, ',');
        float d;
        u32 rgb;
        if (scan(item, d, " : #", hex(rgb)) == 2 && _valid(d))
            for (int ch = 0; ch < 3; ++ch)
                c.ch[ch].add(d, srgb_to_linear(float((rgb >> (16 - 8 * ch)) & 0xff) / 255.f));
    }
    if (!c.ch[0].n)
    {
        Msg("! [snow] [%s] %s: no 'day:#RRGGBB' key, the built-in colour stays", sect, line);
        return false;
    }
    out = c;
    return true;
}

void read_float(const CInifile& ini, pcstr sect, pcstr line, float& out)
{
    if (ini.line_exist(sect, line))
    {
        const float v = ini.r_float(sect, line);
        if (_valid(v))
            out = v;
    }
}

void build_all(SSnowKeys& k)
{
    each_curve(k, [](pcstr, pcstr, DaSeasonCurve& curve) { curve.build(); });
    for (auto& a : k.albedo)
        for (auto& ch : a.ch)
            ch.build();
}

SSnowKeys g_keys;
bool g_keys_loaded = false;

const SSnowKeys& keys()
{
    if (g_keys_loaded)
        return g_keys;
    g_keys_loaded = true;

    SSnowKeys k = silent_keys();

    string_path path;
    FS.update_path(path, "$game_config$", "dead_air_x64_seasons.ltx");
    if (FS.exist(path))
    {
        const CInifile ini(path, TRUE);
        u32 read = 0;
        bool has_means = false;
        each_curve(k, [&](const pcstr section, const pcstr line, DaSeasonCurve& curve) {
            const bool known = read_curve(ini, section, line, curve);
            read += known;
            if (&curve == &k.t_mean)
                has_means = known;
        });
        for (size_t i = 0; i < std::size(albedo_lines); ++i)
            read += read_colour(ini, "snow_keys", albedo_lines[i], k.albedo[i]);
        read_float(ini, "snow_keys", "cap", k.targets.cap);
        k.targets.cap = clampr(k.targets.cap, 0.05f, 2.f);
        // The monthly means when the data has them; a data file with only the annual fit gets the fit.
        k.t_mean_keys = has_means || !ini.line_exist("precip_keys", "t_mean_a");
        for (const auto& [line, member] : precip_floats)
            read_float(ini, "precip_keys", line, k.*member);
        k.tw = std::max(k.tw, 0.1f);
        if (ini.line_exist("precip_keys", "snow_only"))
        {
            float from, to;
            if (scan(ini.r_string("precip_keys", "snow_only"), from, " ,", to) == 2 && _valid(from) && _valid(to))
            {
                k.snow_from = da_season_wrap(from);
                k.snow_to = da_season_wrap(to);
            }
            else
                Msg("! [snow] [precip_keys] snow_only: expected 'from, to' (days)");
        }
        Msg("* [snow] season keys: %u curve(s) from dead_air_x64_seasons.ltx, the rest built in", read);
    }
    else
        Msg("! [snow] dead_air_x64_seasons.ltx not found - built-in snow, precipitation and ice keys");

    build_all(k);
    g_keys = k;
    return g_keys;
}

// ---- Hash -----------------------------------------------------------------------------------------------

// The QA sweep's draws (the climate has the weather's own noise, da_climate.cpp).
float hash01(u32 x)
{
    x ^= x >> 16;
    x *= 0x7feb352du;
    x ^= x >> 15;
    x *= 0x846ca68bu;
    x ^= x >> 16;
    return float(x >> 8) * (1.f / 16777216.f);
}

// ---- State --------------------------------------------------------------------------------------------

SSnowField s_field;
// (Asked by the loading's main line while a job bakes the field.)
std::atomic<bool> s_field_valid{};
std::atomic<u32> s_field_stamp{};
// The readers off the main thread (da_snow_field_read_begin) against a new field or its reset.
std::shared_mutex s_field_readers;
float s_share[da_snow_classes]{}; // class shares of the snow-receiving texels

SSnowFrame s_frame;

std::mutex s_stamp_lock;
xr_vector<SSnowStamp> s_stamps_pending;
xr_vector<SSnowStamp> s_stamps;

SPrecipState s_precip;

struct SPrecipRuntime
{
    s64 block = std::numeric_limits<s64>::min();
    int phase = phase_rain;
    bool glaze = false;
    bool precipitating = false;
    float drift = 0.f; // of the snow the wind lifts off the ground, 0..1
    float t_day = 10.f;
    float hour = 12.f;
    float qa_hour = -1.f;
    double last_game_s = -1.0;
    // The surface of the snow between the season keys: age since the last fresh fall (0 = fresh, 1 = as
    // old as the key allows), a glaze crust that decays, rain soaking into it.
    float age_since = 1.f;
    float crust_evt = 0.f;
    float rain_on_snow = 0.f;
    float fresh_mh = 0.f;
};
SPrecipRuntime s_rt;

// QA overrides (qa_precip, qa_air_temp): never saved.
int s_qa_phase = -1;
float s_qa_air = flt_max;

// What falls: the climate's draw while it drives the weather. With it off a cycle picked by hand snows all winter
// (snow_only, WINTER.md D6) and otherwise rains or snows by the air, the climate's draw only where both fall
// (sleet_air): its phase, sampled for the air's sake, had an October storm come down as sleet - flakes in place of the
// rain's streaks.
int phase_by_air(const SDaClimateSample& w, bool climate, bool snow_only, float t_air)
{
    if (climate)
        return w.phase;
    if (snow_only)
        return phase_snow;
    return t_air >= g_da_fall->sleet_air.y ? phase_rain : t_air <= g_da_fall->sleet_air.x ? phase_snow : w.phase;
}

// Hermite step of x from a to b, 0..1.
float smooth_step(float a, float b, float x)
{
    const float t = clampr((x - a) / (b - a), 0.f, 1.f);
    return t * t * (3.f - 2.f * t);
}

void lut_at(const SSnowField& f, float day, Fvector4& S, Fvector4& Mc)
{
    const float d = da_season_wrap(day);
    const int i0 = std::min(int(d), 364);
    const int i1 = (i0 + 1) % 365;
    const float t = d - float(i0);
    const Fvector4& s0 = f.lut_S[i0];
    const Fvector4& s1 = f.lut_S[i1];
    const Fvector4& m0 = f.lut_Mc[i0];
    const Fvector4& m1 = f.lut_Mc[i1];
    S.set(s0.x + (s1.x - s0.x) * t, s0.y + (s1.y - s0.y) * t, s0.z + (s1.z - s0.z) * t, s0.w + (s1.w - s0.w) * t);
    Mc.set(m0.x + (m1.x - m0.x) * t, m0.y + (m1.y - m0.y) * t, m0.z + (m1.z - m0.z) * t, m0.w + (m1.w - m0.w) * t);
}

float night_factor(float hour)
{
    // 1 through the night, down to 0 by the day's first hour and back up from its last.
    const auto& [from, to] = g_frost->night;
    const auto& [first, last] = g_frost->day;
    const float h = hour - 24.f * std::floor(hour / 24.f);
    if (h >= from || h <= to)
        return 1.f;
    if (h < first)
        return 1.f - (h - to) / (first - to);
    if (h > last)
        return (h - last) / (from - last);
    return 0.f;
}

void reset_runtime()
{
    const float qa_hour = s_rt.qa_hour;
    s_rt = SPrecipRuntime{};
    s_rt.qa_hour = qa_hour;
}

// ---- The snowpack in the season's picture -------------------------------------------------------------------
// The climate's snowpack (da_climate) is one depth of open ground. The level's picture of snow - where it lies
// deeper, thinner, where the melt bares the ground first - is the season LUT of a day; the pack shows the day
// whose open mean depth it has: on the way in (1 Nov .. 15 Feb) a winter that has come that far, on the way out
// (15 Feb .. 15 May) a spring that melted that far. Past the deepest key the same picture deepens.

// Open-ground mean depth of the keys at a day: the covered share times the depth of the covered part.
float open_mean(const SSnowKeys& k, float day)
{
    return k.targets.cover_at(da_snow_open, day) * k.targets.depth_at(da_snow_open, day);
}

struct SPackBranch
{
    static constexpr int n = 241;
    float day[n]{}, depth[n]{};
};

// The branches sampled densely and made monotone (in: running maximum, out: running minimum).
const SPackBranch& pack_branch(bool melting)
{
    static SPackBranch in, out;
    static bool built = false;
    if (!built)
    {
        built = true;
        const SSnowKeys& k = keys();
        const float in_from = g_snow_picture->first_day, in_to = g_snow_picture->fullest_day + 365.f;
        const float out_from = g_snow_picture->fullest_day, out_to = g_snow_picture->bare_day;
        for (int i = 0; i < SPackBranch::n; ++i)
        {
            const float t = float(i) / float(SPackBranch::n - 1);
            in.day[i] = da_season_wrap(in_from + (in_to - in_from) * t);
            in.depth[i] = open_mean(k, in.day[i]);
            out.day[i] = out_from + (out_to - out_from) * t;
            out.depth[i] = open_mean(k, out.day[i]);
            if (i)
            {
                in.depth[i] = std::max(in.depth[i], in.depth[i - 1]);
                out.depth[i] = std::min(out.depth[i], out.depth[i - 1]);
            }
        }
    }
    return melting ? out : in;
}

// The day on the way in (melting = false) or out whose picture has the pack's open mean depth, and the factor the
// picture deepens by past the branch's deepest key.
void pack_day(float old_depth, bool melting, float& day, float& ratio)
{
    const SPackBranch& br = pack_branch(melting);
    constexpr int last = SPackBranch::n - 1;
    ratio = 1.f;
    const float peak = melting ? br.depth[0] : br.depth[last];
    if (old_depth <= 1e-4f)
    {
        day = melting ? br.day[last] : br.day[0];
        return;
    }
    if (old_depth >= peak)
    {
        day = melting ? br.day[0] : br.day[last];
        ratio = peak > 1e-4f ? old_depth / peak : 1.f;
        return;
    }
    day = br.day[last];
    for (int i = 1; i < SPackBranch::n; ++i)
    {
        const float a = br.depth[i - 1], b = br.depth[i];
        if (melting ? b > old_depth : b < old_depth)
            continue;
        const float t = std::abs(b - a) > 1e-6f ? clampr((old_depth - a) / (b - a), 0.f, 1.f) : 1.f;
        day = da_season_wrap(br.day[i - 1] + da_season_wrap(br.day[i] - br.day[i - 1]) * t);
        return;
    }
}

// The last frame's dynamic S / Mc (motion vectors), and the field they belong to.
Fvector4 s_last_S{}, s_last_Mc{};
u32 s_last_stamp = 0;
bool s_last_valid = false;
} // namespace

// ---- Field ----------------------------------------------------------------------------------------------

const SSnowField* da_snow_field() { return s_field_valid ? &s_field : nullptr; }
u32 da_snow_field_stamp() { return s_field_stamp; }

bool da_snow_field_read_begin(u32 stamp)
{
    s_field_readers.lock_shared();
    if (s_field_valid && s_field_stamp == stamp)
        return true;
    s_field_readers.unlock_shared();
    return false;
}

void da_snow_field_read_end() { s_field_readers.unlock_shared(); }

void da_snow_field_set(SSnowField&& field)
{
    const size_t n = size_t(field.dim_x) * size_t(field.dim_z);
    const bool ok = n && field.texel > 0.f && field.ground.size() == n && field.top.size() == n &&
        field.weights.size() == n && field.factors.size() == n && field.lut_S.size() == 365 &&
        field.lut_Mc.size() == 365 && field.clear.size() == n && (field.solid.empty() || field.solid.size() == n) &&
        (field.cover.empty() || field.cover.size() == n) && (field.shelter.empty() || field.shelter.size() == n);
    if (!ok)
    {
        Msg("! [snow] the level's snow field is malformed (%u x %u) - no snow on this level", field.dim_x, field.dim_z);
        da_snow_field_reset();
        return;
    }
    {
        std::unique_lock readers(s_field_readers);
        s_field = std::move(field);
        s_field_valid = true;
        ++s_field_stamp;
    }

    u64 sum[da_snow_classes]{};
    u64 total = 0;
    for (const u32 w : s_field.weights)
    {
        total += w ? 255 : 0;
        for (u32 c = 0; c < da_snow_classes; ++c)
            sum[c] += (w >> (8 * c)) & 0xff;
    }
    for (u32 c = 0; c < da_snow_classes; ++c)
        s_share[c] = total ? float(double(sum[c]) / double(total)) : 0.f;

    da_snow_stamps_forget();
    reset_runtime();
}

void da_snow_stamps_forget()
{
    std::lock_guard lock(s_stamp_lock);
    s_stamps_pending.clear();
    s_stamps.clear();
}

void da_snow_field_reset()
{
    {
        std::unique_lock readers(s_field_readers);
        s_field = {};
        s_field_valid = false;
        ++s_field_stamp;
    }
    for (float& s : s_share)
        s = 0.f;
    {
        std::lock_guard lock(s_stamp_lock);
        s_stamps_pending.clear();
        s_stamps_pending.shrink_to_fit();
        s_stamps.clear();
        s_stamps.shrink_to_fit();
    }
    reset_runtime();
}

const SSnowKeys& da_snow_keys() { return keys(); }
const SSnowTargets& da_snow_targets() { return keys().targets; }

float da_snow_texel_depth(const SSnowField& field, size_t index, const Fvector4& S, const Fvector4& Mc)
{
    const u32 w = field.weights[index];
    if (!w)
        return 0.f;
    const u32 f = field.factors[index];
    const float cap = keys().targets.cap;
    const float A = float(f & 0xff) * (2.f / 255.f);
    const float M = float((f >> 8) & 0xff) * (2.f / 255.f);
    const float n = float((f >> 16) & 0xff) * (2.f / 255.f) - 1.f;
    const float N = float(f >> 24) * (1.f / 255.f);
    const float a_open = A * (1.f + 0.35f * n);
    const float a_road = 1.f + 0.15f * n;
    const float a_drift = (1.f + 0.35f * n) * (0.5f + N);
    const float m_drift = 1.f - 0.3f * N;
    const auto dc = [cap](float s, float a, float mc, float m) { return clampr(s * a - mc * m, 0.f, cap); };
    return (float(w & 0xff) * dc(S.x, a_open, Mc.x, M) + float((w >> 8) & 0xff) * dc(S.y, a_open, Mc.y, M) +
               float((w >> 16) & 0xff) * dc(S.z, a_road, Mc.z, 1.f) + float(w >> 24) * dc(S.w, a_drift, Mc.w, m_drift)) *
        (1.f / 255.f);
}

// ---- Frame ------------------------------------------------------------------------------------------------

const SSnowFrame& da_snow_frame() { return s_frame; }

void da_snow_frame_update()
{
    const SSnowKeys& k = keys();
    const SnowPicture& look = *g_snow_picture;
    const float D = da_season_day();
    const float Dp = da_season_day_prev();
    const bool qa = da_season_qa();

    SSnowFrame f;
    const SSnowField* field = da_snow_field();

    // The climate's snowpack (docs/dead-air/WEATHER.md); the season keys while it is off or a QA sweep drives D.
    const bool dynamic = da_climate_enabled() && !qa;
    const SDaClimateState& pack = da_climate_state();
    float fresh = 0.f;
    // The picture of the pack: up to three season days' pictures, each scaled to the pack's depth, and their weights.
    struct SPicture
    {
        float day, ratio, weight;
    };
    SPicture pics[3]{{D, 1.f, 1.f}, {D, 1.f, 0.f}, {D, 1.f, 0.f}};
    if (dynamic)
    {
        // Quantised to 2 mm: the composites rerun only when the picture moves by a step they can store.
        constexpr float q = 0.002f;
        fresh = std::round(pack.fresh / q) * q;
        const float old = std::max(std::round(pack.depth / q) * q - fresh, 0.f);
        const float d = da_season_wrap(D);
        if (d >= look.fullest_day && d < look.melting_until)
            // The spring's: a pack melting out lies as a spring that melted that far.
            pack_day(old, true, pics[0].day, pics[0].ratio);
        else
        {
            // A winter's pack lies the way the month's own picture lies, only as deep as it is: snow that fell on
            // frozen ground and stayed is a whole cover, thinner or deeper. Only the first snows of November (a warm
            // ground melts them in patches) take the picture of a winter that has come that far. (A thin January pack
            // shown as the first snows lay half thawed, its bare patches ringed with see-through brown.)
            const float open_cal = open_mean(k, D);
            const float w_cal = open_cal > 1e-3f ?
                smooth_step(look.whole_cover.x, look.whole_cover.y, k.targets.cover_at(da_snow_open, D)) :
                0.f;
            pack_day(old, false, pics[0].day, pics[0].ratio);
            pics[0].weight = 1.f - w_cal;
            pics[1] = {D, open_cal > 1e-3f ? old / open_cal : 1.f, w_cal};
            // What a thaw took off the pack since it lay down lies bare in the patches a spring melts first, until
            // a snowfall covers them.
            const float swe = pack.depth * pack.rho;
            const float melted = pack.peak > 0.1f ? clampr(1.f - swe / pack.peak, 0.f, 1.f) : 0.f;
            const float w_melt = smooth_step(look.thaw.x, look.thaw.y, melted);
            pack_day(old, true, pics[2].day, pics[2].ratio);
            pics[2].weight = w_melt;
            pics[0].weight *= 1.f - w_melt;
            pics[1].weight *= 1.f - w_melt;
        }
    }
    const float whiten = std::exp(-fresh / look.fresh_whitens);
    const std::array<float, da_snow_classes>& fresh_share = look.fresh_share;

    if (field)
    {
        f.S.set(0.f, 0.f, 0.f, 0.f);
        f.Mc.set(0.f, 0.f, 0.f, 0.f);
        for (const SPicture& p : pics)
            if (p.weight > 0.f)
            {
                Fvector4 S, Mc;
                lut_at(*field, p.day, S, Mc);
                const float w = p.weight * p.ratio;
                f.S.add(Fvector4().set(S.x * w, S.y * w, S.z * w, S.w * w));
                f.Mc.add(Fvector4().set(Mc.x * w, Mc.y * w, Mc.z * w, Mc.w * w));
            }
        if (dynamic)
        {
            f.S.add(Fvector4().set(fresh * fresh_share[0], fresh * fresh_share[1], fresh * fresh_share[2], fresh * fresh_share[3]));
            f.Mc.mul(whiten);
            const bool same_field = s_last_valid && s_last_stamp == da_snow_field_stamp();
            f.S_prev = same_field ? s_last_S : f.S;
            f.Mc_prev = same_field ? s_last_Mc : f.Mc;
            s_last_S = f.S;
            s_last_Mc = f.Mc;
            s_last_stamp = da_snow_field_stamp();
            s_last_valid = true;
        }
        else
        {
            lut_at(*field, Dp, f.S_prev, f.Mc_prev);
            s_last_valid = false;
        }
    }

    float cover[da_snow_classes], depth[da_snow_classes];
    for (u32 c = 0; c < da_snow_classes; ++c)
    {
        cover[c] = depth[c] = 0.f;
        for (const SPicture& p : pics)
        {
            cover[c] += p.weight * k.targets.cover_at(c, p.day);
            depth[c] += p.weight * p.ratio * k.targets.depth_at(c, p.day);
        }
        if (dynamic)
        {
            // A fresh fall whitens the bare patches; the picture deepens with the pack.
            cover[c] = 1.f - (1.f - cover[c]) * whiten;
            depth[c] = std::min(depth[c] + fresh * fresh_share[c], k.targets.cap);
        }
    }
    f.cover.set(cover[0], cover[1], cover[2], cover[3]);

    // State weights of the keys, shifted toward fresh snow by a recent fall.
    float st[4];
    float total = 0.f;
    for (int i = 0; i < 4; ++i)
    {
        st[i] = clampr(k.state[i].at(D), 0.f, 1.f);
        total += st[i];
    }
    if (total > 1.f)
    {
        for (float& s : st)
            s /= total;
        total = 1.f;
    }
    const float age_key = clampr(k.age.at(D), 0.f, 1.f);
    const float age = qa ? age_key : std::min(age_key, s_rt.age_since);
    const float fresh_boost = age_key > 1e-3f ? clampr(1.f - age / age_key, 0.f, 1.f) : 0.f;
    for (float& s : st)
        s *= 1.f - fresh_boost;
    st[0] += fresh_boost * total;
    f.state.set(st[0], st[1], st[2], st[3]);

    const float crust = clampr(qa ? k.crust.at(D) : std::max(k.crust.at(D), s_rt.crust_evt), 0.f, 1.f);
    float wet = clampr(qa ? k.wet.at(D) : std::max(k.wet.at(D), s_rt.rain_on_snow), 0.f, 1.f);
    // A thawing pack is wet whatever the month.
    if (dynamic)
        wet = std::max(wet, clampr(pack.melt / look.soaking_melt, 0.f, 1.f));
    // The wind's drift: the month's key, and the snow the wind carries now.
    const float drift = clampr(std::max(k.drift.at(D), dynamic ? pack.drift : 0.f), 0.f, 1.f);
    f.surf.set(age, crust, wet, drift);
    f.dirt.set(clampr(k.dirt_road.at(D), 0.f, 1.f), clampr(k.litter_trees.at(D), 0.f, 1.f),
        clampr(k.comp_road.at(D), 0.f, 1.f), k.targets.cap);

    // Trails refill from fresh snow in game time, and from what a blizzard carries;
    // the renderer integrates over real seconds.
    const float time_factor = g_pGamePersistent ? std::max(env::services().weather.Factor(), 0.f) : 1.f;
    const float fill_mh = s_rt.fresh_mh + (dynamic ? look.blizzard_fills * pack.drift : 0.f);
    f.fall.set(s_rt.fresh_mh, fill_mh * time_factor * (1.f / 3600.f), s_precip.air_temp, 0.f);

    if (!field)
    {
        // A level without the snow's field (underground, interiors): its water never freezes.
        f.ice.set(0.f, 0.f, 0.f, 0.f);
    }
    else if (dynamic)
    {
        // The climate's ice: the cover closes over with the thickness (thin ice at the banks first); the snow on it is
        // what fell once it held.
        const float still = pack.ice_cover[0];
        const float flowing = pack.ice_cover[1];
        const float snow_on = std::max(pack.ice_snow[0], pack.ice_snow[1]);
        f.ice.set(still, flowing, clampr(snow_on / look.held_by_ice, 0.f, 1.f) * std::max(still, flowing),
            clampr(snow_on, 0.f, k.targets.cap));
    }
    else
        f.ice.set(clampr(k.ice_still.at(D), 0.f, 1.f), clampr(k.ice_flowing.at(D), 0.f, 1.f),
            clampr(k.ice_snow_cover.at(D), 0.f, 1.f), clampr(k.ice_snow_depth.at(D), 0.f, k.targets.cap));

    const Fvector a_open = k.albedo[0].at(D), a_road = k.albedo[1].at(D), a_trees = k.albedo[2].at(D);
    f.albedo_open.set(a_open.x, a_open.y, a_open.z, 0.f);
    f.albedo_road.set(a_road.x, a_road.y, a_road.z, 0.f);
    f.albedo_trees.set(a_trees.x, a_trees.y, a_trees.z, 0.f);

    f.grass_visible = clampr((g_da_winter->cover_open - cover[da_snow_open]) / g_da_winter->grass_fades, 0.f, 1.f);

    // Level mean depth: class share x covered share x depth of the covered part (the drift key is a 90th
    // percentile, its mean is less).
    float mean = 0.f, any_cover = 0.f;
    if (field)
    {
        for (u32 c = 0; c < da_snow_classes; ++c)
        {
            mean += s_share[c] * cover[c] * depth[c] * (c == da_snow_drift ? look.drift_mean : 1.f);
            any_cover = std::max(any_cover, s_share[c] > 0.f ? cover[c] : 0.f);
        }
    }
    f.mean_depth = mean;
    f.active = field && (mean > 0.f || any_cover > 0.f);

    s_frame = f;
}

// ---- Stamps ---------------------------------------------------------------------------------------------

bool da_snow_stamp_add(const SSnowStamp& stamp)
{
    std::lock_guard lock(s_stamp_lock);
    if (s_stamps_pending.size() >= stamps_max)
        return false;
    s_stamps_pending.push_back(stamp);
    return true;
}

u32 da_snow_stamps_room()
{
    std::lock_guard lock(s_stamp_lock);
    return u32(stamps_max - std::min(s_stamps_pending.size(), stamps_max));
}

const xr_vector<SSnowStamp>& da_snow_stamps() { return s_stamps; }

void da_snow_stamps_publish()
{
    std::lock_guard lock(s_stamp_lock);
    s_stamps.swap(s_stamps_pending);
    s_stamps_pending.clear();
}

// ---- CPU replica ------------------------------------------------------------------------------------------

namespace
{
struct STexelTap
{
    size_t i00, i10, i01, i11;
    float tx, tz;
};

STexelTap tap(const SSnowField& f, float x, float z)
{
    const float fx = (x - f.origin.x) / f.texel - 0.5f;
    const float fz = (z - f.origin.y) / f.texel - 0.5f;
    const float flx = std::floor(fx), flz = std::floor(fz);
    const int mx = int(f.dim_x) - 1, mz = int(f.dim_z) - 1;
    const int x0 = clampr(int(flx), 0, mx), x1 = clampr(int(flx) + 1, 0, mx);
    const int z0 = clampr(int(flz), 0, mz), z1 = clampr(int(flz) + 1, 0, mz);
    STexelTap t;
    t.i00 = size_t(z0) * f.dim_x + size_t(x0);
    t.i10 = size_t(z0) * f.dim_x + size_t(x1);
    t.i01 = size_t(z1) * f.dim_x + size_t(x0);
    t.i11 = size_t(z1) * f.dim_x + size_t(x1);
    t.tx = clampr(fx - flx, 0.f, 1.f);
    t.tz = clampr(fz - flz, 0.f, 1.f);
    return t;
}

float bilerp(const STexelTap& t, float a00, float a10, float a01, float a11)
{
    const float a = a00 + (a10 - a00) * t.tx;
    const float b = a01 + (a11 - a01) * t.tx;
    return a + (b - a) * t.tz;
}
} // namespace

float da_snow_depth_at(float x, float z)
{
    const SSnowField* f = da_snow_field();
    if (!f || !s_frame.active)
        return 0.f;
    const STexelTap t = tap(*f, x, z);
    const Fvector4& S = s_frame.S;
    const Fvector4& Mc = s_frame.Mc;
    // under a cover the sky's snow does not reach the ground (the renderer's shelter, da_snow_level.cs)
    const bool sheltered = !f->shelter.empty();
    const auto at = [&](size_t i) {
        return da_snow_texel_depth(*f, i, S, Mc) * (sheltered ? 1.f - float(f->shelter[i]) * (1.f / 255.f) : 1.f);
    };
    return std::min(bilerp(t, at(t.i00), at(t.i10), at(t.i01), at(t.i11)), da_snow_clear_at(*f, x, z));
}

float da_snow_clear_at(const SSnowField& f, float x, float z)
{
    const STexelTap t = tap(f, x, z);
    const auto at = [&](size_t i) { return da_snow_clear_m(f.clear[i]); };
    return bilerp(t, at(t.i00), at(t.i10), at(t.i01), at(t.i11));
}

float da_snow_open_depth_at(float x, float z)
{
    const SSnowField* f = da_snow_field();
    if (!f || !s_frame.active)
        return 0.f;
    const STexelTap t = tap(*f, x, z);
    const Fvector4& S = s_frame.S;
    const Fvector4& Mc = s_frame.Mc;
    return bilerp(t, da_snow_texel_depth(*f, t.i00, S, Mc), da_snow_texel_depth(*f, t.i10, S, Mc),
        da_snow_texel_depth(*f, t.i01, S, Mc), da_snow_texel_depth(*f, t.i11, S, Mc));
}

float da_snow_surface_y(float x, float z)
{
    const SSnowField* f = da_snow_field();
    if (!f)
        return -flt_max;
    const STexelTap t = tap(*f, x, z);
    // the ground's snow lies on the ground under a cover, on the top elsewhere (a deck the AI walks)
    const bool covers = !f->cover.empty();
    const auto base = [&](size_t i) { return covers && f->cover[i] ? f->ground[i] : f->top[i]; };
    return bilerp(t, base(t.i00), base(t.i10), base(t.i01), base(t.i11)) + da_snow_depth_at(x, z);
}

float da_snow_ground_mean(float x, float z, float radius)
{
    const SSnowField* f = da_snow_field();
    if (!f)
        return -flt_max;
    const auto ground = [f](float px, float pz) {
        const STexelTap t = tap(*f, px, pz);
        return bilerp(t, f->ground[t.i00], f->ground[t.i10], f->ground[t.i01], f->ground[t.i11]);
    };
    float sum = ground(x, z);
    for (u32 i = 0; i < 8; ++i)
    {
        const float angle = PI_DIV_4 * float(i);
        const float dx = _cos(angle) * radius, dz = _sin(angle) * radius;
        sum += ground(x + dx, z + dz) + ground(x + dx * 0.5f, z + dz * 0.5f);
    }
    return sum / 17.f;
}

// ---- Precipitation -------------------------------------------------------------------------------------

const SPrecipState& da_precip() { return s_precip; }

void da_precip_rate(float density, float liquid, float drift, float& rain_mmh, float& extinction)
{
    // A full density is heavy rain; as snow a tenth of that in water, which closes the view far sooner by the
    // millimetre. A blizzard leaves a couple of hundred metres (docs/dead-air/WEATHER.md).
    const float d15 = powf(density, 1.5f);
    rain_mmh = g_da_fall->rain_full * d15 * liquid;
    const float snow_mmh = g_da_fall->snow_full * d15 * (1.f - liquid);
    extinction = (rain_mmh > 0.f ? 0.312f * powf(rain_mmh, 0.67f) : 0.f) +
        (snow_mmh > 0.f ? 2.5f * powf(snow_mmh, 0.7f) : 0.f) + g_da_fall->blowing_haze * drift * drift;
}

SPrecipState da_precip_of(float density)
{
    SPrecipState state = s_precip;
    const float liquid = clampr(state.liquid, 0.f, 1.f);
    state.snow_rate = density >= EPS_L ? clampr(density * std::sqrt(density) * (1.f - liquid), 0.f, 1.f) : 0.f;
    da_precip_rate(density, liquid, s_rt.drift, state.rain_mmh, state.extinction);
    return state;
}

void da_precip_tick(CEnvironment& env)
{
    const SSnowKeys& k = keys();
    const float D = da_season_day();
    const bool qa = da_season_qa();
    const float dt = Device.fTimeDelta;
    const float density = clampr(env.weather.now.rain_density, 0.f, 1.f);
    const bool precipitating = density >= EPS_L;

    // Game clock: absolute environment time (saved with the game), so every draw below is a function of
    // where the game is, not of when this session started.
    const double game_s = g_pWorld ? double(g_pWorld->GetEnvironmentGameTime()) * 0.001 : double(Device.fTimeGlobal);
    const double game_days = game_s / 86400.0;
    double dt_game_s = s_rt.last_game_s < 0.0 ? 0.0 : game_s - s_rt.last_game_s;
    s_rt.last_game_s = game_s;
    // A sleep or a time skip advances the snow by the skip, a load backwards does nothing.
    dt_game_s = std::clamp(dt_game_s, 0.0, double(g_snow_picture->longest_skip) * 86400.0);

    // Hour: the game's, frozen while a QA command drives the season (frost and dew stop strobing).
    float hour = env.weather.Clock() / 3600.f;
    if (qa)
    {
        if (s_rt.qa_hour < 0.f)
            s_rt.qa_hour = hour;
        hour = s_rt.qa_hour;
    }
    else
        s_rt.qa_hour = -1.f;
    s_rt.hour = hour;

    // ---- Air temperature: climatology + synoptic anomaly + diurnal swing (da_climate) ----------------
    // The climate's air when it drives the weather (its own swing under its own cloud and rain, docs/dead-air/
    // WEATHER.md); otherwise its day's mean with the swing the weather's density flattens.
    const SDaClimateSample& w = da_climate_now();
    const bool climate = da_climate_enabled() && !qa;
    const float t_mean = k.mean_temperature(D);
    const float range = std::max(k.t_range.at(D), 0.f);
    s_rt.t_day = qa ? t_mean : w.t_day;
    float t_air = climate ? w.t_air :
                            s_rt.t_day + 0.5f * range * (1.f - g_da_fall->swing_flattens * density) *
                                std::cos(PI_MUL_2 * (hour - g_da_fall->warmest_hour) / 24.f);

    // ---- Phase: drawn once per block of hours of game time (QA: every half second of wall time) -------
    const s64 block = qa ? s64(std::floor(Device.fTimeGlobal / 0.5f)) : s64(std::floor(game_days * da_fall_draws()));
    const bool first_tick = s_rt.block == std::numeric_limits<s64>::min();
    if (block != s_rt.block)
    {
        s_rt.block = block;
        const u32 b = u32(u64(block) & 0xffffffffu) ^ u32(u64(block) >> 32);
        if (!qa)
        {
            // The block's draw of the climate (the same one the snowpack's history took).
            s_rt.phase = phase_by_air(w, climate, k.snow_only(D), t_air);
            s_rt.glaze = w.glaze;
        }
        else
        {
            if (k.snow_only(D))
                s_rt.phase = phase_snow;
            else
            {
                // No weather noise in a sweep: the climatological shares of the day itself.
                const float ps = std::max(k.p_snow.at(D), 0.f), pm = std::max(k.p_mixed.at(D), 0.f),
                            pr = std::max(k.p_rain.at(D), 0.f);
                const float sum = std::max(ps + pm + pr, 1e-4f);
                const float u = hash01(b * 0x9E3779B1u ^ 0x6A09E667u);
                s_rt.phase = u < ps / sum ? phase_snow : u < (ps + pm) / sum ? phase_sleet : phase_rain;
            }
            const float glaze_p = clampr(k.glaze.at(D), 0.f, 1.f) / std::max(1.f - clampr(k.p_snow.at(D), 0.f, 1.f), 0.05f);
            s_rt.glaze = s_rt.phase != phase_snow && hash01(b * 0xC2B2AE35u ^ 0x61A2u) < glaze_p;
        }
    }
    // The phase follows the climate's draw as its blocks turn over between two ticks of ours.
    if (!qa && s_rt.phase != phase_by_air(w, climate, k.snow_only(D), t_air))
    {
        s_rt.phase = phase_by_air(w, climate, k.snow_only(D), t_air);
        s_rt.glaze = w.glaze;
    }

    const int phase = s_qa_phase >= 0 ? s_qa_phase : s_rt.phase;
    const bool glaze = s_qa_phase < 0 && s_rt.glaze;

    if (precipitating)
        t_air = da_fall_air(t_air, phase, glaze);
    if (s_qa_air < flt_max)
        t_air = s_qa_air;

    // Liquid share eases over a few seconds: the sheet changes from streaks to flakes as items are reborn.
    const float liquid_target = da_fall_liquid(phase);
    if (qa || first_tick)
        s_precip.liquid = liquid_target;
    else
        s_precip.liquid += (liquid_target - s_precip.liquid) * (1.f - std::exp(-dt / g_da_fall->phase_eases));
    if (std::abs(s_precip.liquid - liquid_target) < 1e-3f)
        s_precip.liquid = liquid_target;

    s_rt.drift = da_climate_outdoors() && !env.weather.EffectRules() ? clampr(da_climate_state().drift, 0.f, 1.f) : 0.f;
    s_precip = da_precip_of(density);
    s_precip.air_temp = t_air;
    // The climate's lightning comes with its thunder sky; with the climate off a cycle's own bolts strike while it
    // rains, as the stock weathers do (a draw by the month's thunder share left an autumn storm picked by hand silent).
    s_precip.thunder_ok = phase == phase_rain && (!climate || w.thunder);
    s_rt.precipitating = precipitating;

    // ---- Frost and dew --------------------------------------------------------------------------------
    const float night = night_factor(hour);
    float frost_target, dew_target;
    if (qa)
    {
        frost_target = clampr(k.frost_night.at(D), 0.f, 1.f) * night;
        dew_target = (1.f - clampr(k.frost_night.at(D), 0.f, 1.f)) * night * (t_mean > 2.f ? 1.f : 0.f);
    }
    else
    {
        // Hoarfrost needs a freeze and no rain washing it off; dew needs a dry night above freezing.
        const float freezes = clampr((g_frost->frost_from - t_air) / g_frost->frost_full, 0.f, 1.f);
        frost_target = freezes * (1.f - density * s_precip.liquid);
        dew_target = night * clampr(t_air / g_frost->dew_full, 0.f, 1.f) * (1.f - freezes) * (1.f - density);
    }
    if (qa)
    {
        s_precip.frost = frost_target;
        s_precip.dew = dew_target;
    }
    else
    {
        const float hours = float(dt_game_s) / 3600.f;
        const float k_frost =
            1.f - std::exp(-hours / (frost_target > s_precip.frost ? g_frost->frost_forms : g_frost->frost_goes));
        const float k_dew = 1.f - std::exp(-hours / g_frost->dew_forms);
        s_precip.frost += (frost_target - s_precip.frost) * k_frost;
        s_precip.dew += (dew_target - s_precip.dew) * k_dew;
    }
    s_precip.frost = clampr(s_precip.frost, 0.f, 1.f);
    s_precip.dew = clampr(s_precip.dew, 0.f, 1.f);

    // ---- Fresh snow and the snow surface between the keys -------------------------------------------
    s_rt.fresh_mh = s_precip.snow_rate * g_da_fall->snow_full / g_da_fall->fresh_density;
    if (!qa)
    {
        const SnowPicture& look = *g_snow_picture;
        const float days = float(dt_game_s / 86400.0);
        const float fresh_m = s_rt.fresh_mh * float(dt_game_s / 3600.0);
        // New snow makes the surface fresh again; otherwise it ages on the key's scale.
        if (fresh_m > 0.f)
            s_rt.age_since = std::max(s_rt.age_since - fresh_m / look.renewed_by, 0.f);
        else
            s_rt.age_since = std::min(s_rt.age_since + days / look.ages_in, 1.f);
        s_rt.crust_evt = std::max(s_rt.crust_evt - days / look.crust_lasts, 0.f);
        if (precipitating && glaze)
            s_rt.crust_evt = 1.f;
        const float soak = precipitating && s_precip.liquid > look.soaking_rain && t_air > 0.f ? density * s_precip.liquid : 0.f;
        s_rt.rain_on_snow = soak > s_rt.rain_on_snow ? soak :
                                                       std::max(s_rt.rain_on_snow - days * look.soak_dries, soak);
    }
}

// ---- QA console -----------------------------------------------------------------------------------------

namespace
{
class CCC_QaPrecip final : public IConsole_Command
{
public:
    CCC_QaPrecip(pcstr name) : IConsole_Command(name) {}
    void Execute(pcstr args) override
    {
        if (!xr_strcmp(args, "auto"))
            s_qa_phase = -1;
        else if (!xr_strcmp(args, "snow"))
            s_qa_phase = phase_snow;
        else if (!xr_strcmp(args, "sleet"))
            s_qa_phase = phase_sleet;
        else if (!xr_strcmp(args, "rain"))
            s_qa_phase = phase_rain;
        else
        {
            InvalidSyntax();
            return;
        }
        Msg("[qa] precip %s", s_qa_phase < 0 ? "auto" : phase_name[s_qa_phase]);
    }
    void Info(TInfo& I) override { xr_strcpy(I, "force what falls: auto | snow | sleet | rain (QA, never saved)"); }
    void fill_tips(vecTips& tips, u32) override
    {
        tips.emplace_back("auto");
        tips.emplace_back("snow");
        tips.emplace_back("sleet");
        tips.emplace_back("rain");
    }
};

class CCC_QaAirTemp final : public IConsole_Command
{
public:
    CCC_QaAirTemp(pcstr name) : IConsole_Command(name) {}
    void Execute(pcstr args) override
    {
        if (!xr_strcmp(args, "off"))
        {
            s_qa_air = flt_max;
            Msg("[qa] air_temp off");
            return;
        }
        float t;
        if (scan(args, t) != 1 || !_valid(t) || t < -60.f || t > 60.f)
        {
            InvalidSyntax();
            return;
        }
        s_qa_air = t;
        Msg("[qa] air_temp %.1f C", t);
    }
    void Info(TInfo& I) override { xr_strcpy(I, "pin the air temperature: <C> | off (QA, never saved)"); }
};

class CCC_QaSnowState final : public IConsole_Command
{
public:
    CCC_QaSnowState(pcstr name) : IConsole_Command(name) { bEmptyArgsHandled = true; }
    void Execute(pcstr) override
    {
        const SSnowFrame& f = s_frame;
        const SPrecipState& p = s_precip;
        const SSnowField* field = da_snow_field();
        Msg("[qa] snow_state day %.2f (prev %.2f)%s, active %d, mean %.3f m, grass_visible %.3f", da_season_day(),
            da_season_day_prev(), da_season_qa() ? " qa" : "", f.active ? 1 : 0, f.mean_depth, f.grass_visible);
        Msg("[qa] snow_state S %.3f %.3f %.3f %.3f | Mc %.3f %.3f %.3f %.3f | cover %.2f %.2f %.2f %.2f", f.S.x, f.S.y,
            f.S.z, f.S.w, f.Mc.x, f.Mc.y, f.Mc.z, f.Mc.w, f.cover.x, f.cover.y, f.cover.z, f.cover.w);
        Msg("[qa] snow_state state %.2f %.2f %.2f %.2f | age %.2f crust %.2f wet %.2f drift %.2f | dirt %.2f litter %.2f "
            "comp %.2f cap %.3f",
            f.state.x, f.state.y, f.state.z, f.state.w, f.surf.x, f.surf.y, f.surf.z, f.surf.w, f.dirt.x, f.dirt.y,
            f.dirt.z, f.dirt.w);
        Msg("[qa] snow_state fall %.4f m/h refill %.6f m/s | ice still %.2f flowing %.2f cover %.2f depth %.3f",
            f.fall.x, f.fall.y, f.ice.x, f.ice.y, f.ice.z, f.ice.w);
        Msg("[qa] snow_state precip %s (%s%s) liquid %.2f snow %.2f air %.1f C day %.1f C hour %.1f frost %.2f dew "
            "%.2f thunder %d",
            phase_name[s_qa_phase >= 0 ? s_qa_phase : s_rt.phase], s_qa_phase >= 0 ? "forced" : "drawn",
            s_rt.glaze ? ", glaze" : "", p.liquid, p.snow_rate, p.air_temp, s_rt.t_day, s_rt.hour, p.frost, p.dew,
            p.thunder_ok ? 1 : 0);
        if (field)
        {
            const Fvector& eye = Device.vCameraPosition;
            Msg("[qa] snow_state field %u x %u @ %.2f m, shares %.3f %.3f %.3f %.3f, stamps %u, depth here %.3f m, "
                "surface %.2f",
                field->dim_x, field->dim_z, field->texel, s_share[0], s_share[1], s_share[2], s_share[3],
                u32(s_stamps.size()), da_snow_depth_at(eye.x, eye.z), da_snow_surface_y(eye.x, eye.z));
        }
        else
            Msg("[qa] snow_state no snow field on this level");
    }
    void Info(TInfo& I) override { xr_strcpy(I, "print the snow and precipitation state of this frame (QA)"); }
};
} // namespace

void da_snow_register_console()
{
    static bool registered = false;
    if (registered || !Console)
        return;
    registered = true;
    static CCC_QaPrecip qa_precip("qa_precip");
    static CCC_QaAirTemp qa_air_temp("qa_air_temp");
    static CCC_QaSnowState qa_snow_state("qa_snow_state");
    Console->AddCommand(&qa_precip);
    Console->AddCommand(&qa_air_temp);
    Console->AddCommand(&qa_snow_state);
}
