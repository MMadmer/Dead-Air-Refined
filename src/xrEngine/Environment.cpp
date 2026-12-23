#include "stdafx.h"
#pragma hdrstop

#include "Render.h"

#include "Environment.h"
#include "xr_efflensflare.h"
#include "Rain.h"
#include "thunderbolt.h"
#include "WindVegSound.h"
#include "xrHemisphere.h"
#include "da_snow_field.h"
#include "da_climate.h"
#include "da_ice.h"

#include "IGame_Level.h"
#include "xrMaterialSystem/GameMtlLib.h"

#include "xrCore/xrCore.h"
#include "xrCommon/xr_hash_map.h"

#include "Include/xrRender/EnvironmentRender.h"
#include "Include/xrRender/LensFlareRender.h"
#include "Include/xrRender/RainRender.h"
#include "Include/xrRender/ThunderboltRender.h"

//////////////////////////////////////////////////////////////////////
// Construction/Destruction
//////////////////////////////////////////////////////////////////////
float psVisDistance = 1.f;

// real WEATHER->WFX transition time
#define WFX_TRANS_TIME 5.f

namespace
{
struct EnvironmentResourcePair
{
    CEnvDescriptor* first{};
    CEnvDescriptor* second{};
};

struct EnvironmentResourceState
{
    bool device_ready{};
    EnvironmentResourcePair active;
};

// Keep lazy GPU ownership outside the exported CEnvironment layout.
xr_flat_hash_map<CEnvironment*, EnvironmentResourceState> environment_resource_states;
std::atomic<float> environment_season{0.f};

bool contains(const EnvironmentResourcePair& pair, const CEnvDescriptor* descriptor)
{
    return pair.first == descriptor || pair.second == descriptor;
}

template <typename F>
void for_each_unique(const EnvironmentResourcePair& pair, F&& function)
{
    if (pair.first)
        function(pair.first);
    if (pair.second && pair.second != pair.first)
        function(pair.second);
}
} // namespace

//////////////////////////////////////////////////////////////////////////
// environment
CEnvironment::CEnvironment()
{
    environment_season.store(0.f, std::memory_order_relaxed);
    OnDeviceCreate();

    fTimeFactor = 12.f;

    reset_water_body(); // no level yet, so no water known and an empty wave table

    // fill clouds hemi verts & faces
    const Fvector* verts;
    CloudsVerts.resize(xrHemisphereVertices(2, verts));
    CopyMemory(&CloudsVerts.front(), verts, CloudsVerts.size() * sizeof(Fvector));
    const u16* indices;
    CloudsIndices.resize(xrHemisphereIndices(2, indices));
    CopyMemory(&CloudsIndices.front(), indices, CloudsIndices.size() * sizeof(u16));

    string_path filePath;
    const auto load_config = [&filePath](pcstr path) -> CInifile*
    {
        if (FS.update_path(filePath, "$game_config$", path, false))
            return xr_new<CInifile>(filePath, true, true, false);
        return nullptr;
    };

    m_ambients_config                = load_config("environment\\ambients.ltx");
    m_sound_channels_config          = load_config("environment\\sound_channels.ltx");
    m_effects_config                 = load_config("environment\\effects.ltx");

    // The snow and precipitation QA commands (qa_precip, qa_air_temp, qa_snow_state).
    da_snow_register_console();
}

CEnvironment::~CEnvironment()
{
    OnDeviceDestroy();

    CInifile::Destroy(m_ambients_config);
    m_ambients_config = nullptr;

    CInifile::Destroy(m_sound_channels_config);
    m_sound_channels_config = nullptr;

    CInifile::Destroy(m_effects_config);
    m_effects_config = nullptr;
}

float CEnvironment::GetRainVolume() { return eff_Rain ? eff_Rain->GetVolume() : 0.f; }

float CEnvironment::GetRainExposure() const { return eff_Rain ? eff_Rain->GetExposure() : 0.f; }

float CEnvironment::GetRainCover() const { return eff_Rain ? eff_Rain->GetCover() : 1.f; }
void CEnvironment::QaRainReport() const
{
    if (eff_Rain)
        eff_Rain->QaReport();
    // The sheet's wind (dxRainRender.cpp) and what the footprints and the shots' wakes would add to it.
    const Fvector& eye = Device.vCameraPosition;
    const Fvector sheet = wind.State().At(eye, 6.f, false), all = wind.State().At(eye, 6.f);
    Msg("[qa] rain wind at the eye %.2f %.2f m/s, with the footprints and the shots %.2f %.2f", sheet.x, sheet.z, all.x, all.z);
}

float CEnvironment::GetWetness() const { return GetCurrentWetness(); }

float CEnvironment::GetSnowFactor() const { return GetCurrentSnowFactor(); }

float GetCurrentSeason() { return environment_season.load(std::memory_order_relaxed); }

float CEnvironment::GetSeason() const { return GetCurrentSeason(); }

void CEnvironment::SetSeason(float factor)
{
    R_ASSERT2(_valid(factor), "Invalid season factor");
    environment_season.store(factor, std::memory_order_relaxed);
}

void CEnvironment::SetCurrentEnvironmentPair(CEnvDescriptor* first, CEnvDescriptor* second)
{
    environment_detail::acquire_resources(*this, first, second);
    Current[0] = first;
    Current[1] = second;
    environment_detail::commit_resources(*this, first, second);
}

void CEnvironment::RefreshCurrentEnvironmentResources()
{
    R_ASSERT2((Current[0] && Current[1]) || (!Current[0] && !Current[1]),
        "Weather resource refresh requires a complete descriptor pair");
    if (!Current[0])
        return;

    CEnvDescriptor* first = Current[0];
    CEnvDescriptor* second = Current[1];
    SetCurrentEnvironmentPair(nullptr, nullptr);
    SetCurrentEnvironmentPair(first, second);
}

void environment_detail::acquire_resources(
    CEnvironment& environment, CEnvDescriptor* first, CEnvDescriptor* second)
{
    R_ASSERT2((first && second) || (!first && !second),
        "Weather resource transition requires either two descriptors or none");

    auto& state = environment_resource_states[&environment];
    if (!state.device_ready)
        return;

    const EnvironmentResourcePair next{ first, second };
    for_each_unique(next, [&state](CEnvDescriptor* descriptor)
    {
        if (contains(state.active, descriptor))
            return;

        R_ASSERT3(descriptor->m_pDescriptor, "Weather descriptor has no renderer", descriptor->m_identifier.c_str());
        descriptor->on_device_create();
    });
}

void environment_detail::commit_resources(
    CEnvironment& environment, CEnvDescriptor* first, CEnvDescriptor* second)
{
    R_ASSERT2((first && second) || (!first && !second),
        "Weather resource transition requires either two descriptors or none");
    R_ASSERT2(environment.Current[0] == first && environment.Current[1] == second,
        "Weather resource transition was committed before publishing the descriptor pair");

    if (first)
        environment.CurrentEnv.begin_pair(*first, *second);

    auto& state = environment_resource_states[&environment];
    if (!state.device_ready)
        return;

    if (first && g_pWorld)
        environment.m_pRender->lerp(environment.CurrentEnv, &*first->m_pDescriptor, &*second->m_pDescriptor);
    else
        environment.m_pRender->Clear();

    const EnvironmentResourcePair previous = state.active;
    state.active = { first, second };
    for_each_unique(previous, [&state](CEnvDescriptor* descriptor)
    {
        if (!contains(state.active, descriptor))
            descriptor->on_device_destroy();
    });
}

void environment_detail::restore_resources(CEnvironment& environment)
{
    auto& state = environment_resource_states[&environment];
    R_ASSERT2(!state.device_ready, "Weather resources were restored without a matching device destroy");

    state.device_ready = true;
    if (!state.device_ready)
        return;

    acquire_resources(environment, environment.Current[0], environment.Current[1]);
    commit_resources(environment, environment.Current[0], environment.Current[1]);
}

void environment_detail::release_resources(CEnvironment& environment)
{
    const auto it = environment_resource_states.find(&environment);
    if (it == environment_resource_states.end())
        return;

    EnvironmentResourceState& state = it->second;
    if (state.device_ready)
    {
        environment.m_pRender->Clear();
        for_each_unique(state.active, [](CEnvDescriptor* descriptor) { descriptor->on_device_destroy(); });
    }
    environment_resource_states.erase(it);
}

void CEnvironment::Invalidate()
{
    bWFX = false;
    Current[0] = nullptr;
    Current[1] = nullptr;
    if (eff_LensFlare)
        eff_LensFlare->Invalidate();

    CurrentEnv.env_ambient = nullptr; // hack
    CurrentEnv.lens_flare  = nullptr; // hack
    CurrentEnv.thunderbolt = nullptr; // hack

    environment_detail::commit_resources(*this, nullptr, nullptr);
}

float CEnvironment::TimeDiff(float prev, float cur)
{
    if (prev > cur)
        return (DAY_LENGTH - prev) + cur;
    else
        return cur - prev;
}

float CEnvironment::TimeWeight(float val, float min_t, float max_t)
{
    float weight = 0.f;
    float length = TimeDiff(min_t, max_t);
    if (!fis_zero(length, EPS))
    {
        if (min_t > max_t)
        {
            if ((val >= min_t) || (val <= max_t))
                weight = TimeDiff(min_t, val) / length;
        }
        else
        {
            if ((val >= min_t) && (val <= max_t))
                weight = TimeDiff(min_t, val) / length;
        }
        clamp(weight, 0.f, 1.f);
    }
    return weight;
}

void CEnvironment::ChangeGameTime(float game_time)
{
    fGameTime = NormalizeTime(fGameTime + game_time);
}

// env_time_pin: the weather clock held at one second of the day whatever the level's clock says
// (frame parity on the QA stand). -1 = follow the level.
float g_env_time_pin = -1.f;

void CEnvironment::SetGameTime(float game_time, float time_factor)
{
    if (g_env_time_pin >= 0.f)
        game_time = g_env_time_pin;

    // The sky clock: the cycles' dawn and dusk land on the season's sunrise and sunset. A weather effect holds the
    // offset (its keys are laid out on the clock it started on); afterwards, a season jump or the option switched,
    // the offset eases over to the new one at six sky seconds a second instead of jumping the sky.
    const auto pm12 = [](float v) { return v - DAY_LENGTH * std::floor(v / DAY_LENGTH + 0.5f); };
    const float target = pm12(da_sky_clock(game_time, da_season_day()) - game_time);
    const float step = sky_offset_level < 0.f ? DAY_LENGTH : std::abs(pm12(game_time - sky_offset_level));
    if (!sky_offset_valid || g_env_time_pin >= 0.f || step > 600.f)
    {
        // A load, a pinned clock, a sleep or a time jump: the sky of the new moment at once.
        sky_offset = target;
        sky_offset_valid = true;
        sky_jumped |= sky_offset_level >= 0.f && step > 600.f;
    }
    else if (!bWFX)
    {
        const float d = pm12(target - sky_offset);
        const float most = 6.f * std::max(step, 1.f);
        sky_offset += clampr(d, -most, most);
    }
    sky_offset_level = game_time;
    fLevelTime = game_time;
    const float sky = NormalizeTime(game_time + sky_offset);

    if (bWFX)
        wfx_time -= TimeDiff(fGameTime, sky);
    fGameTime = sky;
    fTimeFactor = time_factor;
}

void CEnvironment::SplitTime(float time, u32& hours, u32& minutes, u32& seconds) const
{
    u32 current_time_u32 = iFloor(time);
    current_time_u32 = current_time_u32 % (24 * 60 * 60);

    hours = current_time_u32 / (60 * 60);
    current_time_u32 %= (60 * 60);

    minutes = current_time_u32 / 60;
    seconds = current_time_u32 % 60;
}

float CEnvironment::NormalizeTime(float tm)
{
    R_ASSERT2(_valid(tm), "Invalid environment time");
    if (tm >= 0.f && tm <= DAY_LENGTH)
        return tm;

    tm = fmodf(tm, DAY_LENGTH);
    if (fis_zero(tm))
        return 0.f;
    return tm < 0.f ? tm + DAY_LENGTH : tm;
}

void CEnvironment::SetWeather(shared_str name, bool forced)
{
    if (name.size())
    {
        auto it = WeatherCycles.find(name);
        if (it == WeatherCycles.end())
        {
            Msg("! Invalid weather name: %s", name.c_str());
            return;
        }
        R_ASSERT3(it != WeatherCycles.end(), "Invalid weather name.", name.c_str());
        R_ASSERT3(!it->second.empty(), "Weather cycle has no descriptors", name.c_str());

        CEnvDescriptor* next_first = nullptr;
        CEnvDescriptor* next_second = nullptr;
        if (forced)
        {
            SelectEnvs(&it->second, next_first, next_second, fGameTime);
            environment_detail::acquire_resources(*this, next_first, next_second);
        }

        CurrentCycleName = it->first;
        if (forced)
        {
            bWFX = false;
            if (eff_LensFlare)
                eff_LensFlare->Invalidate();
            CurrentEnv.env_ambient = nullptr;
            CurrentEnv.lens_flare = nullptr;
            CurrentEnv.thunderbolt = nullptr;
        }

        if (!bWFX)
        {
            CurrentWeather = &it->second;
            CurrentWeatherName = it->first;
            CurrentEnv.soc_style = CurrentWeather->soc_style;
        }

        if (forced)
        {
            Current[0] = next_first;
            Current[1] = next_second;
            environment_detail::commit_resources(*this, next_first, next_second);
        }
    }
    else
    {
        FATAL("! Empty weather name");
    }
}

bool CEnvironment::SetWeatherFX(shared_str name)
{
    // A refusal here used to be silent, and the callers ignore the result: a surge whose
    // fx_blowout was refused runs to completion with a clear sky and 10x game time - the
    // "racing moon, no blowout" reports. Name every refusal so the session log carries the cause.
    if (bWFX)
    {
        Msg("! SetWeatherFX [%s]: refused, effect [%s] is already playing", name.c_str() ? name.c_str() : "",
            Current[0] ? Current[0]->m_identifier.c_str() : "");
        return false;
    }
    if (name.size())
    {
        auto it = WeatherFXs.find(name);
        R_ASSERT3(it != WeatherFXs.end(), "Invalid weather effect name.", name.c_str());
        // Reachable, not impossible: a save made mid-surge resumes its manager before the first
        // weather pair is selected. Refuse instead of asserting; the caller already handles false.
        if (!CurrentWeather || !Current[0] || !Current[1])
        {
            Msg("! SetWeatherFX [%s]: refused, the base weather pair is not selected yet", name.c_str());
            return false;
        }

        EnvVec* previous_weather = CurrentWeather;
        EnvVec* next_weather = &it->second;
        R_ASSERT3(next_weather->size() >= 3, "Weather effect requires a transition, body, and terminator", name.c_str());

        const float rewind_tm = WFX_TRANS_TIME * fTimeFactor;
        const float start_tm = fGameTime + rewind_tm;
        const float current_length = TimeDiff(Current[0]->exec_time, Current[1]->exec_time);
        const float time_to_next = TimeDiff(fGameTime, Current[1]->exec_time);

        std::sort(next_weather->begin(), next_weather->end(), sort_env_etl_pred);
        CEnvDescriptor* C0 = next_weather->at(0);
        CEnvDescriptor* C1 = next_weather->at(1);
        CEnvDescriptor* CE = next_weather->at(next_weather->size() - 2);
        CEnvDescriptor* CT = next_weather->at(next_weather->size() - 1);
        if (fis_zero(time_to_next, EPS))
        {
            C0->copy(*Current[1]);
            C0->exec_time = NormalizeTime(fGameTime);
        }
        else
        {
            C0->copy(*Current[0]);
            C0->exec_time = NormalizeTime(fGameTime - ((rewind_tm / time_to_next) * current_length - rewind_tm));
        }
        C1->copy(*Current[1]);
        C1->exec_time = NormalizeTime(start_tm);
        for (auto t_it = next_weather->begin() + 2; t_it != next_weather->end() - 1; ++t_it)
            (*t_it)->exec_time = NormalizeTime(start_tm + (*t_it)->exec_time_loaded);
        SelectEnv(previous_weather, WFX_end_desc[0], CE->exec_time);
        SelectEnv(previous_weather, WFX_end_desc[1], WFX_end_desc[0]->exec_time + 0.5f);
        CT->copy(*WFX_end_desc[0]);
        CT->exec_time = NormalizeTime(CE->exec_time + rewind_tm);

        std::sort(next_weather->begin(), next_weather->end(), sort_env_pred);
        environment_detail::acquire_resources(*this, C0, C1);

        CurrentWeather = next_weather;
        CurrentWeatherName = it->first;
        CurrentEnv.soc_style = next_weather->soc_style;
        wfx_time = TimeDiff(fGameTime, CT->exec_time);
        bWFX = true;
        Current[0] = C0;
        Current[1] = C1;
        environment_detail::commit_resources(*this, C0, C1);
    }
    else
    {
        FATAL("! Empty weather effect name");
    }
    return true;
}

bool CEnvironment::StartWeatherFXFromTime(shared_str name, float time)
{
    if (!SetWeatherFX(name))
        return false;

    for (auto& env : *CurrentWeather)
        env->exec_time = NormalizeTime(env->exec_time - wfx_time + time);

    std::sort(CurrentWeather->begin(), CurrentWeather->end(), sort_env_pred);
    CEnvDescriptor* resumed_first = nullptr;
    CEnvDescriptor* resumed_second = nullptr;
    SelectEnvs(CurrentWeather, resumed_first, resumed_second, fGameTime);
    environment_detail::acquire_resources(*this, resumed_first, resumed_second);
    Current[0] = resumed_first;
    Current[1] = resumed_second;
    environment_detail::commit_resources(*this, resumed_first, resumed_second);
    wfx_time = time;
    return true;
}

void CEnvironment::StopWFX()
{
    VERIFY(CurrentCycleName.size());
    const auto cycle = WeatherCycles.find(CurrentCycleName);
    R_ASSERT3(cycle != WeatherCycles.end(), "Invalid weather cycle after weather effect", CurrentCycleName.c_str());
    R_ASSERT2(WFX_end_desc[0] && WFX_end_desc[1], "Weather effect has no valid destination pair");

    environment_detail::acquire_resources(*this, WFX_end_desc[0], WFX_end_desc[1]);

    bWFX = false;
    CurrentCycleName = cycle->first;
    CurrentWeather = &cycle->second;
    CurrentWeatherName = cycle->first;
    CurrentEnv.soc_style = CurrentWeather->soc_style;
    Current[0] = WFX_end_desc[0];
    Current[1] = WFX_end_desc[1];
    environment_detail::commit_resources(*this, Current[0], Current[1]);
}

IC bool lb_env_pred(const CEnvDescriptor* x, float val) { return x->exec_time < val; }
void CEnvironment::SelectEnv(EnvVec* envs, CEnvDescriptor*& e, float gt)
{
    auto env = std::lower_bound(envs->begin(), envs->end(), gt, lb_env_pred);
    if (env == envs->end())
    {
        e = envs->front();
    }
    else
    {
        e = *env;
    }
}

void CEnvironment::SelectEnvs(EnvVec* envs, CEnvDescriptor*& e0, CEnvDescriptor*& e1, float gt)
{
    auto env = std::lower_bound(envs->begin(), envs->end(), gt, lb_env_pred);
    if (env == envs->end())
    {
        e0 = *(envs->end() - 1);
        e1 = envs->front();
    }
    else
    {
        e1 = *env;
        if (env == envs->begin())
            e0 = *(envs->end() - 1);
        else
            e0 = *(env - 1);
    }
}

void CEnvironment::SelectEnvs(float gt)
{
    VERIFY(CurrentWeather);
    CEnvDescriptor* next_first = Current[0];
    CEnvDescriptor* next_second = Current[1];

    if (!Current[0] || !Current[1])
    {
        R_ASSERT2(!Current[0] && !Current[1], "Weather descriptor pair is only partially initialized");
        VERIFY(!bWFX);
        SelectEnvs(CurrentWeather, next_first, next_second, gt);
        sky_jumped = false;
    }
    else if (sky_jumped && !bWFX)
    {
        // The step to the next key below waits for the old pair's end: past a night slept through it would keep
        // the evening's sky until the evening comes again.
        SelectEnvs(CurrentWeather, next_first, next_second, gt);
        sky_jumped = false;
    }
    else
    {
        bool bSelect = false;
        if (Current[0]->exec_time > Current[1]->exec_time)
        {
            // terminator
            bSelect = (gt > Current[1]->exec_time) && (gt < Current[0]->exec_time);
        }
        else
        {
            bSelect = (gt > Current[1]->exec_time);
        }
        if (bSelect)
        {
            next_first = Current[1];
            SelectEnv(CurrentWeather, next_second, gt);
        }
        else
        {
            return;
        }
    }

    environment_detail::acquire_resources(*this, next_first, next_second);
    Current[0] = next_first;
    Current[1] = next_second;
    environment_detail::commit_resources(*this, next_first, next_second);
}

void CEnvironment::lerp()
{
    if (bWFX && (wfx_time <= 0.f))
        StopWFX();

    SelectEnvs(fGameTime);
    VERIFY(Current[0] && Current[1]);

    // modifiers
    CEnvModifier EM;
    EM.far_plane = 0;
    EM.fog_color.set(0, 0, 0);
    EM.fog_density = 0;
    EM.ambient.set(0, 0, 0);
    EM.sky_color.set(0, 0, 0);
    EM.hemi_color.set(0, 0, 0);
    EM.use_flags.zero();

    Fvector view = Device.vCameraPosition;
    float mpower = 0;
    for (auto& mit : Modifiers)
        mpower += EM.sum(mit, view);

    // final lerp
    const float current_weight = TimeWeight(fGameTime, Current[0]->exec_time, Current[1]->exec_time);
    CurrentEnv.lerp(*this, *Current[0], *Current[1], current_weight, EM, mpower);
    m_pRender->lerp(CurrentEnv, &*Current[0]->m_pDescriptor, &*Current[1]->m_pDescriptor);
}

// The lattice hash of the puddles' noise, one text for the shaders and for the engine.
#include "../../packaging/dead-air-x64/compatibility/gamedata/shaders/r3/da_lattice.h"

// ---- CPU replica of the puddle-shader noise (da_puddles.h) -------------------------------
// The same formulas in fp32 and the same integer lattice hash (da_lattice.h): gameplay decides "did
// this land in water" with the same picture the player sees. Minor GPU/CPU rounding drift only
// matters within a few centimetres of a puddle's edge - acceptable for a hit test.
static float da_cpu_vnoise(float px, float py)
{
    const float ix = floorf(px), iy = floorf(py);
    float fx = px - ix, fy = py - iy;
    fx = fx * fx * (3.f - 2.f * fx);
    fy = fy * fy * (3.f - 2.f * fy);
    const float a = da_lattice_hash(ix, iy, 0u);
    const float b = da_lattice_hash(ix + 1.f, iy, 0u);
    const float c = da_lattice_hash(ix, iy + 1.f, 0u);
    const float d = da_lattice_hash(ix + 1.f, iy + 1.f, 0u);
    return (a * (1.f - fx) + b * fx) * (1.f - fy) + (c * (1.f - fx) + d * fx) * fy;
}

// The fill-map rung of the preset ladder (r__puddle_fill), the same number the shader reads out
// of da_wet_params.x. Declared here rather than pulled from the render DLL: this file is the
// CPU half of the mask and has to branch on exactly what the pixel shader branched on.
extern int ps_r__puddle_fill;

// How far a full dip raises the noise's level, in the noise's own 0..1 domain.
// DA_PUDDLE_FILL_GAIN in da_puddles.h is the same number; the two masks are one mask.
static constexpr float da_puddle_fill_gain = .8f;
// How far under a water body's surface the ground holds no puddle (DA_PUDDLE_SUBMERGED).
static constexpr float da_puddle_submerged = .02f;

float CEnvironment::SamplePuddleMask(const Fvector& pos, float ground_ny)
{
    const float wet = eff_puddle_wet;
    if (wet < 0.01f || eff_puddle_size < 0.005f)
        return 0.f;
    const float slope = clampr((_abs(ground_ny) - 0.62f) * 2.2f, 0.f, 1.f);
    if (slope < 0.01f)
        return 0.f;
    // The shader's hemi "open sky" gate is stood in by the shelter ray: rain does not pool
    // under a roof, and neither does the shader draw water there.
    if (env::Sheltered(pos))
        return 0.f;
    // Under a pond the water body stands, not a puddle (the shader's water field test).
    if (float surface, bed; water_at(pos, surface, bed) && surface > pos.y + da_puddle_submerged)
        return 0.f;
    float n = da_cpu_vnoise(pos.x * 0.33f, pos.z * 0.33f) * 0.62f +
        da_cpu_vnoise(pos.x * 1.10f, pos.z * 1.10f) * 0.38f;

    // The baked fill map raises the noise's level in the dips - the same line the shader runs, on
    // the same data, behind the same rung of the ladder. Off the map (or on a level with no bake)
    // the noise stands alone, which is also what the shader does, so the footprint test is spelled
    // out here rather than hidden behind a zero the map could legitimately hold.
    if (ps_r__puddle_fill > 0 && !puddle_fill.empty())
    {
        const float u = (pos.x - water_field_bounds.vMin.x) * water_field_inv_extent.x;
        const float v = (pos.z - water_field_bounds.vMin.z) * water_field_inv_extent.y;
        if (u >= 0.f && u <= 1.f && v >= 0.f && v <= 1.f)
            n = clampr(n + puddle_fill_at(pos) * da_puddle_fill_gain, 0.f, 1.f);
    }

    const float thr =
        0.86f + (0.30f - 0.86f) * clampr(eff_puddle_size, 0.f, 1.f) + (1.f - wet) * 0.15f;
    float s = clampr((n - thr) / 0.10f, 0.f, 1.f);
    s = s * s * (3.f - 2.f * s); // smoothstep(0, 0.10, n - thr)
    return s * wet * slope;
}

void CEnvironment::water_hit(const Fvector& pos, float radius, EWaterHit kind)
{
    // A body sliding into water fires a contact every physics step: one ring per spot per
    // quarter second, the rest is the same splash.
    if (kind == EWaterHit::ring)
        for (const auto& h : water_hits)
            if (h.used && h.kind == EWaterHit::ring && Device.fTimeGlobal - h.birth < 0.25f &&
                h.pos.distance_to_sqr(pos) < 0.35f * 0.35f)
                return;

    // Drains outrank rings (the pecking-order lesson from the wind motors: a burst of
    // bullet rings must never evict the crater a grenade just dried).
    SWaterHit* slot = nullptr;
    for (auto& h : water_hits)
        if (!h.used)
        {
            slot = &h;
            break;
        }
    if (!slot)
    {
        // A full pool. The victim is the ring the eye can see LEAST of, not the oldest by the
        // clock - and if even that one is still plainly visible, the new ring is dropped rather
        // than snapping a live one out of the water. Eight rings on screen at once is already a
        // firefight; a ninth nobody will miss, a wave vanishing mid-spread everybody will.
        for (auto& h : water_hits)
            if (h.kind == EWaterHit::ring && (!slot || h.amp < slot->amp))
                slot = &h;
        if (slot && slot->amp > 0.30f)
            slot = nullptr;
    }
    if (!slot && kind == EWaterHit::drain)
        for (auto& h : water_hits)
            if (!slot || h.birth < slot->birth)
                slot = &h;
    if (!slot)
        return;

    slot->used = true;
    slot->kind = kind;
    slot->pos = pos;
    slot->radius = radius;
    slot->birth = Device.fTimeGlobal;
    slot->amp = 1.f;
    // Whether the ripple field sees this ring born. Inside its window the sim digs the dimple
    // and carries the wave from there, and the analytic ring is only drawn past the window's
    // edge; born outside it the ring has no wave in the field at all, so the analytic one is
    // drawn everywhere, window included - otherwise a ring watched from the bank vanishes the
    // moment the player walks far enough for the window to swallow it. The slot's radius is
    // how far the ring is meant to run, not how big the splash was: the dimple is the CAVITY
    // the hit opens, four and a half centimetres per metre of reach - 6 cm for a bullet, 7 for
    // a boot - growing faster past the two metres only a blast reaches, to half a metre and
    // up. The cavity's radius is what decides the ring's wavelengths - a Gaussian trough of
    // radius a puts exp(-k^2 a^2 / 4) into wavenumber k, so at 11 cm the hand-wide crests that
    // make a pistol's ring readable got a twentieth of the amplitude the invisible half-metre
    // swell did - and a bullet's rings ARE those crests: a narrow, deep cavity, which is what
    // a round at seven hundred metres a second opens.
    slot->crater = 0.f;
    if (kind == EWaterHit::ring && water_ripple_win.z > 0.f)
    {
        const float half = water_ripple_win.z * 0.5f - water_ripple_edge;
        if (_abs(pos.x - water_ripple_win.x) < half && _abs(pos.z - water_ripple_win.y) < half)
            slot->crater = clampr(0.045f * radius + 0.08f * std::max(radius - 2.f, 0.f), 0.04f, 1.0f);
    }

    if (ps_e_wind_dbg)
        Msg("* [water] %s r=%.1f at (%.0f, %.0f, %.0f)", kind == EWaterHit::drain ? "drain" : "ring",
            radius, pos.x, pos.y, pos.z);
}

// The preset's wave-row budget (xrRender_console.cpp), defined next to the other shared render
// knobs in xr_ioc_cmd.cpp.
extern int ps_r__water_waves;
// Ripple-field resolution the preset picked, in texels (0 = no field, the analytic rings only).
// The window solved below has to agree with the target the renderer created at that size.
extern int ps_r__water_ripple_active;
// "This level holds water", published for the render DLL, which cannot see CEnvironment. Written
// only here so the two can never disagree about it.
extern bool g_da_level_has_water;

void CEnvironment::set_water_bodies(const SWaterBody* bodies, int count)
{
    water_body_count = clampr(count, 0, water_body_max);
    for (int i = 0; i < water_body_count; ++i)
    {
        water_bodies[i] = bodies[i];
        water_bodies[i].depth = clampr(bodies[i].depth, 0.05f, 40.f);
    }
    // The fetch and the depth these carry are inputs of the wave table, so whatever the old
    // level seeded is stale: force the next solve to re-seed rather than wait for the wind.
    water_seed_wind = -1.f;
    g_da_level_has_water = water_body_count > 0;
}

void CEnvironment::reset_water_body()
{
    water_body_count = 0;
    g_da_level_has_water = false;
    water_mean_depth = 1.5f;
    water_seed_wind = -1.f;
    water_wave_count = 0.f;
    ZeroMemory(water_wave, sizeof(water_wave));
    water_body.set(water_mean_depth, 120.f, 0.f, 0.f);
    // The baked field describes the SAME level, so it is stale the moment the bodies are.
    // Both level load and level unload already go through here; the bake therefore has to run
    // after this call, which is where it sits (measure_water_body, Level_load.cpp).
    reset_water_field();
    // So is the level's snow bake (da_snow_bake.cpp runs after the water bake).
    da_snow_field_reset();
    // Nothing is wading on a level that is not loaded yet.
    for (auto& w : water_wakes)
        w.used = false;
    ZeroMemory(water_wake_pos, sizeof(water_wake_pos));
    ZeroMemory(water_wake_par, sizeof(water_wake_par));
    water_wake_active = 0.f;
    water_ripple_win.set(0.f, 0.f, 0.f, 0.f);
}

// ---- The baked water field ----------------------------------------------------------------
void CEnvironment::set_water_field(xr_vector<SWaterTexel>&& texels, xr_vector<float>&& fill, const Fbox& world_bounds)
{
    constexpr size_t need = size_t(water_field_dim) * size_t(water_field_dim);
    if (texels.size() != need || !world_bounds.is_valid())
    {
        reset_water_field();
        return;
    }

    water_field = std::move(texels);
    // Kept exactly as long as the field, whatever the bake handed over: everything downstream -
    // the upload, the CPU replica - indexes the two with one index and one bounds test.
    puddle_fill = std::move(fill);
    if (puddle_fill.size() != need)
        puddle_fill.assign(need, 0.f);
    water_field_bounds = world_bounds;

    const float ex = std::max(world_bounds.vMax.x - world_bounds.vMin.x, EPS_S);
    const float ez = std::max(world_bounds.vMax.z - world_bounds.vMin.z, EPS_S);
    water_field_inv_extent.set(1.f / ex, 1.f / ez);
    water_field_texel = ex / float(water_field_dim);
}

void CEnvironment::reset_water_field()
{
    water_field.clear();
    water_field.shrink_to_fit(); // 16 MB has no business surviving into the next level
    puddle_fill.clear();
    puddle_fill.shrink_to_fit();
    water_class.clear();
    water_class.shrink_to_fit();
    water_field_bounds.invalidate();
    water_field_inv_extent.set(0.f, 0.f);
    water_field_texel = 1.f;
    eye_under_depth = 0.f;
    eye_under_surface = 0.f;
    eye_probe = {};
}

// Texel of the baked field a world point falls in, or -1 when there is no field or the point
// is outside its footprint. Nearest texel, no filtering: gameplay wants a yes/no answer and
// the bake is already a rasterisation.
static int da_water_field_texel(const CEnvironment& env, const Fvector& p)
{
    if (env.water_field.empty())
        return -1;
    const float u = (p.x - env.water_field_bounds.vMin.x) * env.water_field_inv_extent.x;
    const float v = (p.z - env.water_field_bounds.vMin.z) * env.water_field_inv_extent.y;
    if (u < 0.f || u >= 1.f || v < 0.f || v >= 1.f)
        return -1;
    constexpr int dim = CEnvironment::water_field_dim;
    const int x = clampr(int(u * float(dim)), 0, dim - 1);
    const int z = clampr(int(v * float(dim)), 0, dim - 1);
    return z * dim + x;
}

float CEnvironment::water_surface_at(const Fvector& p) const
{
    const int at = da_water_field_texel(*this, p);
    if (at < 0 || !water_field[at].mask)
        return -flt_max;
    return water_field[at].surface;
}

float CEnvironment::water_bed_at(const Fvector& p) const
{
    const int at = da_water_field_texel(*this, p);
    if (at < 0 || !water_field[at].mask)
        return -flt_max;
    return water_field[at].bed;
}

float CEnvironment::water_shore_dist(const Fvector& p) const
{
    const int at = da_water_field_texel(*this, p);
    // The distance transform is defined everywhere the field is, water or bank, so this one
    // does not gate on the mask - "how far to the nearest bank" is the question a wader asks
    // from the dry side too.
    if (at < 0)
        return -flt_max;
    return water_field[at].shore;
}

bool CEnvironment::water_at(const Fvector& p, float& surface, float& bed) const
{
    const int at = da_water_field_texel(*this, p);
    if (at < 0 || !water_field[at].mask)
        return false;
    surface = water_field[at].surface;
    bed = water_field[at].bed;
    return true;
}

void CEnvironment::set_water_class(xr_vector<u8>&& flow)
{
    water_class = std::move(flow);
    if (water_class.size() != water_field.size())
        water_class.assign(water_field.size(), 0);
}

// Value noise of 20 m lobes, the same integer hash and fade as da_water_ice_noise in water.ps, so the
// ragged ice edge and the polynyas the picture draws are where gameplay finds them.
static float da_ice_noise(float x, float z)
{
    const float px = x * 0.05f, pz = z * 0.05f;
    const float fx = std::floor(px), fz = std::floor(pz);
    const int ix = int(fx), iz = int(fz);
    float tx = px - fx, tz = pz - fz;
    tx = tx * tx * (3.f - 2.f * tx);
    tz = tz * tz * (3.f - 2.f * tz);
    const auto h = [](int cx, int cz) {
        u32 v = u32(cx) * 0x8da6b343u ^ u32(cz) * 0xd8163841u;
        v ^= v >> 15;
        v *= 0x2c1b3c6du;
        v ^= v >> 12;
        v *= 0x297a2d39u;
        v ^= v >> 15;
        return float(v >> 8) * (1.f / 16777216.f);
    };
    const float a = h(ix, iz) + (h(ix + 1, iz) - h(ix, iz)) * tx;
    const float b = h(ix, iz + 1) + (h(ix + 1, iz + 1) - h(ix, iz + 1)) * tx;
    return a + (b - a) * tz;
}

bool CEnvironment::water_flowing_at(const Fvector& p) const
{
    const int at = da_water_field_texel(*this, p);
    return at >= 0 && size_t(at) < water_class.size() && water_class[at] == water_class_running;
}

float CEnvironment::ice_at(const Fvector& p) const
{
    // A hole broken into it is open water (da_ice.h).
    if (da_ice_in_hole(p))
        return 0.f;
    const Fvector4& k = da_snow_frame().ice;
    if (std::max(k.x, k.y) < 0.02f)
        return 0.f;
    const float n01 = da_ice_noise(p.x, p.z);
    const int at = da_water_field_texel(*this, p);
    if (at < 0 || !water_field[at].mask)
    {
        // Water the field does not carry (a passable sheet that is not liquid): still water, patchy
        // while the key is partial.
        return k.x < 0.02f ? 0.f : clampr((k.x * 1.2f - n01) * 5.f, 0.f, 1.f);
    }
    // Ice grows out from the banks: the front stands key * reach metres from the nearest bank, ragged
    // by the noise. Both close over completely at key 1 (past the 32 m the shore distance is clamped to);
    // running water's key lags, so it keeps a lane over the current longer.
    const u8 cls = size_t(at) < water_class.size() ? water_class[at] : 0;
    // Water indoors never freezes.
    if (cls == water_class_indoor)
        return 0.f;
    const bool flowing = cls == water_class_running;
    const float key = flowing ? k.y : k.x;
    if (key < 0.02f)
        return 0.f;
    const float reach = key * (flowing ? 40.f : 38.f);
    return clampr((reach - water_field[at].shore + 3.f * (n01 * 2.f - 1.f)) * 0.5f, 0.f, 1.f);
}

namespace
{
// How far the column ray starts above the point. Callers pass ground points (a character's feet),
// and a ray born on the floor it stands on would report that floor as a roof. Capped at half the
// depth so a point just under the surface still starts below it.
constexpr float water_column_lift = 0.10f;
// How far past the field's sheet the ray may find the water. The sheet is the highest liquid
// triangle over the whole texel, and a sloped stream stands higher at the point than at the
// texel centre by up to its gradient times a texel.
constexpr float water_column_reach = 0.25f;
// Travel a memoised answer stays good for. Static geometry makes the answer a function of
// position, and across a few centimetres it only changes at a solid face.
constexpr float water_probe_slack = 0.05f;
// A solid face this close under the water it lies beneath is the bank or a patch of ground modelled
// flush with the surface, not a roof over the point: one such face in the marsh blocked the column.
constexpr float water_column_coplanar = 0.02f;
}

bool CEnvironment::water_column_at(const Fvector& p, float& surface, float& bed, SWaterProbe* memo) const
{
    float sheet;
    if (!water_at(p, sheet, bed) || p.y >= sheet)
        return false;
    surface = sheet;

    if (memo && memo->valid && _abs(p.x - memo->at.x) < water_probe_slack &&
        _abs(p.z - memo->at.z) < water_probe_slack && _abs(p.y - memo->at.y) < water_probe_slack)
    {
        if (!memo->open)
            return false;
        surface = memo->surface;
        return p.y < surface;
    }

    if (!g_pWorld)
        return false;
    CObjectSpace& space = g_pWorld->ObjectSpace;
    const CDB::TRI* tris = space.GetStaticTris();

    const float depth = sheet - p.y;
    const float lift = _min(water_column_lift, 0.5f * depth);
    Fvector start = p;
    start.y += lift;
    const float range = depth - lift + water_column_reach;

    // Every face on the segment, both windings: a cellar ceiling faces down at the ray, the ground
    // or a floor above it faces away, and the water sheet itself is seen from underneath.
    static thread_local CDB::COLLIDER collider;
    static const Fvector up = {0.f, 1.f, 0.f};
    collider.ray_query(0, space.GetStaticModel(), start, up, range);

    float liquid = flt_max, solid = flt_max;
    const size_t mtl_count = GMLib.CountMaterial();
    for (const CDB::RESULT& r : *collider.r_get())
    {
        const u16 idx = u16(tris[r.id].material);
        const SGameMtl* m = idx < mtl_count ? GMLib.GetMaterialByIdx(idx) : nullptr;
        if (m && m->Flags.test(SGameMtl::flLiquid))
            liquid = _min(liquid, r.range);
        // Passable faces (foliage cards, fake volumes) never keep water off anything.
        else if (!m || !m->Flags.test(SGameMtl::flPassable))
            solid = _min(solid, r.range);
    }

    // In the water only when the water is the first thing above: no sheet at all over this exact
    // spot means the texel was only partly wet, and a solid face first means a roof, a floor or
    // the ground between the point and a sheet that belongs to somewhere else.
    const bool open = liquid < flt_max && liquid <= solid + water_column_coplanar;
    if (open)
        surface = start.y + liquid;
    if (memo)
    {
        memo->at = p;
        memo->surface = surface;
        memo->open = open;
        memo->valid = true;
    }
    return open && p.y < surface;
}

// The fill map, read the way the shader reads it: bilinear over the same footprint, clamped at
// the edges, zero outside. Point-sampling the field is right for a rasterised coverage mask and
// wrong here - the fill is a smooth scalar and the two halves of a puddle have to agree.
//
// The one drift left against the GPU is that the upload rounds each texel to fp16 before the
// hardware interpolates, so the two answers differ by well under a millimetre of depth.
float CEnvironment::puddle_fill_at(const Fvector& p) const
{
    if (puddle_fill.empty())
        return 0.f;

    const float u = (p.x - water_field_bounds.vMin.x) * water_field_inv_extent.x;
    const float v = (p.z - water_field_bounds.vMin.z) * water_field_inv_extent.y;
    if (u < 0.f || u > 1.f || v < 0.f || v > 1.f)
        return 0.f;

    constexpr int dim = water_field_dim;
    const float fx = u * float(dim) - .5f;
    const float fz = v * float(dim) - .5f;
    const int bx = iFloor(fx), bz = iFloor(fz);
    const float tx = fx - float(bx), tz = fz - float(bz);

    const int x0 = clampr(bx, 0, dim - 1), x1 = clampr(bx + 1, 0, dim - 1);
    const int z0 = clampr(bz, 0, dim - 1), z1 = clampr(bz + 1, 0, dim - 1);

    const float top = puddle_fill[size_t(z0) * dim + size_t(x0)] * (1.f - tx) +
        puddle_fill[size_t(z0) * dim + size_t(x1)] * tx;
    const float bot = puddle_fill[size_t(z1) * dim + size_t(x0)] * (1.f - tx) +
        puddle_fill[size_t(z1) * dim + size_t(x1)] * tx;
    return top + (bot - top) * tz;
}

// A hand across the visor. One sweep at a time: the animation that triggers this is a second long
// and the player can hold the key down through all of it, and restarting the sweep every frame
// would park the hand at the near edge and clean nothing.
//
// The delay is not padding. The game has to put away whatever is in the hands before the cleaning
// item can be drawn, and then that item has its own draw animation - so the glass is wiped some
// way into all of it, not at the moment the player asked. Without it the water cleared while the
// player was still watching their own hands holster a rifle.
void CEnvironment::visor_wipe(float delay, float len)
{
    if (visor.wipe_start >= 0.f && Device.fTimeGlobal < visor.wipe_start + visor.wipe_len)
        return;
    visor.wipe_len = clampr(len, 0.05f, 4.f);
    visor.wipe_start = Device.fTimeGlobal + clampr(delay, 0.f, 4.f);
}

// 0 while the hand has not reached the glass, 1 once it is off the far edge. The renderer turns
// this into a position and a direction; keeping the mapping there is what lets the sweep be a
// shape - it eases in and out, as an arm does - without the engine having to agree about it.
float CEnvironment::visor_wipe_phase() const
{
    if (visor.wipe_start < 0.f)
        return 1.f;
    return clampr((Device.fTimeGlobal - visor.wipe_start) / _max(visor.wipe_len, 0.01f), 0.f, 1.f);
}

// A continuous wake: something is moving through the water here. Unlike water_hit this is fed
// every frame for as long as the source keeps wading, so a repeat call REFRESHES the slot it
// already owns instead of consuming a new one.
void CEnvironment::water_wake(const Fvector& pos, float radius, float strength, const Fvector2& vel, u32 id)
{
    const float now = Device.fTimeGlobal;

    // Same source, same slot: the footprint moves with the foot rather than leaving a trail of
    // eight dying spots behind it. By id and not by distance - a walker's two feet pass within
    // a hand of each other every stride, and a slot that jumped between them was a source
    // flickering at the frame rate.
    SWaterWake* slot = nullptr;
    for (auto& w : water_wakes)
        if (w.used && w.id == id)
        {
            slot = &w;
            break;
        }
    if (!slot)
        for (auto& w : water_wakes)
            if (!w.used)
            {
                slot = &w;
                break;
            }
    // Full pool: the faintest wake gives way, so the actor's own bow wave never loses its slot
    // to a distant mutant's.
    if (!slot)
        for (auto& w : water_wakes)
            if (!slot || w.strength < slot->strength)
                slot = &w;
    if (!slot)
        return;

    if (!slot->used)
    {
        slot->used = true;
        slot->birth = now;
    }
    slot->pos = pos;
    slot->radius = std::max(radius, 0.02f);
    slot->strength = strength;
    slot->vel = vel;
    slot->id = id;
    slot->touched = now;
}

// Shortest signed distance between two headings, radians.
static float da_wrap_pi(float a)
{
    a = fmodf(a + PI, PI_MUL_2);
    if (a < 0.f)
        a += PI_MUL_2;
    return a - PI;
}

// Cox & Munk 1954 below their own data. The clean fit's 0.003 intercept is the ocean's residual
// swell, and a pond has none: under about half a metre a second the wind raises no capillary at
// all and the water is a mirror, so the threshold comes off the wind and the law fades in over
// the next metre a second instead of starting from the intercept. da_w_mss in
// da_water_common.h is the same law per pixel and must stay so.
static float water_mss(float U)
{
    const float u = std::max(U - 0.5f, 0.f);
    return 1e-4f + (0.003f + 5.12e-3f * u) * std::min(u, 1.f);
}

// The sea the wind has raised, and the eight waves seeded from it. Solved once per frame on the
// REAL frame dt, not the wind service's fixed tick: the low-pass below is the sea's own inertia
// and has nothing to do with the noise clock.
void CEnvironment::water_tick(float delta)
{
    // A sea has inertia; a gust does not resize it. Three seconds of low-pass over the 10 m
    // wind is exactly what separates "the wind has picked up" from "a gust went through".
    // Frozen wind (screenshots) must not let the sea keep growing under a still frame.
    const env::WindFrame& air = wind.State();
    if (air.time < water_wind_time)
        water_wind_lp = -1.f;
    water_wind_time = air.time;
    const float step = air.frozen ? 0.f : delta;
    const float u10 = std::max(air.SpeedMs(), 0.f);
    if (water_wind_lp < 0.f)
        water_wind_lp = u10; // first frame: no swell-in from zero
    else
        water_wind_lp += (u10 - water_wind_lp) * (1.f - expf(-step / 3.f));
    const float U = std::max(water_wind_lp, 0.f);

    // Fetch: the run of open water the wind gets to work over, taken from the water body the
    // camera is standing at and projected onto the current heading - a pond that is long
    // east-west genuinely gets choppier in an easterly. Picking the NEAREST body rather than
    // one box around every puddle on the level matters: a map-wide box hands a two-metre pool
    // the fetch of a lake, and fetch is most of what sets the wave size.
    const float dx = _sin(air.dir);
    const float dz = _cos(air.dir);
    float fetch = 120.f;
    if (water_body_count > 0)
    {
        const Fvector& cam = Device.vCameraPosition;
        int best = 0;
        float best_d = flt_max;
        for (int i = 0; i < water_body_count; ++i)
        {
            Fvector near_pt;
            water_bodies[i].extent.getcenter(near_pt);
            near_pt.x = clampr(cam.x, water_bodies[i].extent.vMin.x, water_bodies[i].extent.vMax.x);
            near_pt.z = clampr(cam.z, water_bodies[i].extent.vMin.z, water_bodies[i].extent.vMax.z);
            const float ddx = cam.x - near_pt.x;
            const float ddz = cam.z - near_pt.z;
            const float d = ddx * ddx + ddz * ddz;
            if (d < best_d)
            {
                best_d = d;
                best = i;
            }
        }
        const Fbox& e = water_bodies[best].extent;
        water_mean_depth = water_bodies[best].depth;
        fetch = (e.vMax.x - e.vMin.x) * _abs(dx) + (e.vMax.z - e.vMin.z) * _abs(dz);
    }
    // The body's box is the fetch a lake would have; the profile says what the water in it
    // really offers. A marsh is a lattice of reed islands - half a kilometre by the box, tens
    // of metres by the water - and that difference is a slow swell against no swell at all.
    const SWaterProfile& wprof = water_profile[0];
    const float X = clampr(fetch, 5.f, std::max(wprof.fetch_max, 5.f));
    const float damp = clampr(wprof.wave_damp, 0.f, 1.f);

    // Fetch-limited growth (Hasselmann/JONSWAP). Every term is a product of the friction
    // velocity, so dead calm gives zero rather than a division by one: U = 0 -> ust = 0 -> Hs
    // and lambda collapse to zero, and the floors below keep both finite and positive.
    constexpr float cbrt_g = 2.140703f; // cbrt(9.81)
    const float cd = 0.001f * (1.1f + 0.035f * U);
    const float ust = U * _sqrt(cd);
    const float hs = std::max(0.0413f * ust * _sqrt(X / 9.81f), 0.0005f) * damp;
    const float lam = std::max(0.0898f * powf(X * ust, 2.f / 3.f) / cbrt_g, 0.06f);
    // Cox & Munk for everything too small to be a wave, through the calm threshold
    // (water_mss), then the profile's damping on the whole budget: vegetation and a still
    // backwater take slope out of waves, detail and roughness alike. The shader re-derives
    // the same law per pixel against the local gust tongue and the scum.
    const float mss = water_mss(U) * damp;

    // ---- The wave table. -------------------------------------------------------------------
    // The shader reads a heading as dir = (cos theta, sin theta) in world XZ, while the service
    // publishes the wind as da_wind_state.xy = (sin, cos) of its heading. Same vector, quarter
    // turn between the two conventions - hence the pi/2 minus, and not a negation.
    const float heading = PI_DIV_2 - air.dir;
    // Re-seeded only when the sea has actually moved. It is a handful of sqrts, but a re-seed
    // every frame would also walk the phases, which the eye reads as the whole surface twitching.
    // The thresholds are deliberately coarse. A re-seed moves every wavenumber, and the shader
    // runs its phase off an absolute clock, so even a one per cent change lands as a jump of
    // whole cycles once that clock is minutes old. The carry-over below cancels the temporal
    // part of it, but the spatial k*x term still shifts, and doing that on every gust would
    // make the surface crawl. A re-seed should be a change in the weather, not a gust.
    const bool moved = water_seed_wind < 0.f ||
        _abs(U - water_seed_wind) > 0.20f * std::max(water_seed_wind, 1.0f) ||
        _abs(da_wrap_pi(heading - water_seed_dir)) > deg2rad(15.f);

    if (moved)
    {
        water_seed_wind = U;
        water_seed_dir = heading;

        // The amplitudes come out of the SLOPE budget, not out of the wave height. This surface
        // is drawn as a normal and never as geometry, and the Cox-Munk mss above is the slope
        // variance of the whole real surface - so the explicit waves may take only a share of
        // it and what is left is the width of the specular lobe.
        //
        // Distributing the wave HEIGHT across the bands instead, with a steepness cap on top,
        // is the obvious thing to write and it is wrong: eight bands then sum to several times
        // the real slope variance, the shader's roughness budget (mss - explicit - detail) goes
        // negative, and the sun collapses to a mirror line on a visibly choppy pond.
        //
        // Equal variance per band is the Phillips equilibrium result - a k^-3 slope spectrum is
        // flat per octave - so var_i = target/n and A_i = sqrt(2*var_i)/k_i. Hs stays what the
        // fetch relations said and is published for the one thing that wants a HEIGHT: the
        // width of the shoreline foam band.
        // How many rows the preset lets the surface evaluate. The slope budget is spread over
        // the rows that survive rather than the tail being simply dropped, so a lower tier is a
        // coarser sea and not a calmer one.
        //
        // The band set also stops where the waves stop being renderable. At a light breeze the
        // peak is already only 6-9 cm long and eight geometric bands run down to 8 mm - a
        // wavelength no pixel of this surface can resolve at any distance, so all it can add is
        // aliasing. Everything below the floor belongs in the Cox-Munk roughness instead, which
        // is exactly where it goes: fewer bands means each surviving one carries more of the
        // slope budget, and what is never spent stays in the specular lobe.
        constexpr float lam_min = 0.10f;
        int n_waves = clampr(ps_r__water_waves, 1, 8);
        while (n_waves > 0 && lam * powf(0.75f, float(n_waves - 1)) < lam_min)
            --n_waves;

        // The bands that fit above the floor, and the rows the preset allows. A young sea at a
        // short fetch has one or two bands at most, and one sinusoid per band is corduroy - long
        // parallel crests marching in step, which no real chop has ever looked like. The rows
        // are therefore bands TIMES headings: the surplus rows re-draw the same band at other
        // headings across the wind, which is what a young sea's wide directional spread IS, so
        // eight rows are always eight crossing trains whatever the fetch.
        const int n_bands = n_waves;
        const int n_rows = n_bands ? clampr(ps_r__water_waves, 1, 8) : 0;

        float wnum[8];
        for (int b = 0; b < n_bands; ++b)
            wnum[b] = PI_MUL_2 / (lam * powf(0.75f, float(b)));
        // Equal variance per ROW: var = target / n_rows and A = sqrt(2 var) / k.
        const float kA = n_rows ? _sqrt(2.f * (0.5f * mss / float(n_rows))) : 0.f;
        // Every row carries the same slope amplitude by construction (A = kA / k), so the
        // steepness sum is just n*kA. The cap is a safety net rather than a shaping term: at
        // these slope budgets it does not bind below a full gale, but without it a summed sine
        // surface folds its normals over and turns inside out.
        const float steep = kA * float(n_rows);
        const float cap = steep > 0.8f ? 0.8f / steep : 1.f;
        // Where the copies of a band sit across the wind, in units of the band's own spread:
        // the first pair a full spread either side, the rest filling in between, so the crests
        // cross at every angle the spread allows instead of at one.
        static constexpr float across[8] = {1.f, -1.f, 0.45f, -0.45f, 0.8f, -0.8f, 0.2f, -0.2f};

        ZeroMemory(water_wave, sizeof(water_wave));
        for (int r = 0; r < n_rows; ++r)
        {
            // Interleaved, so the first rows already cover every band; widening sharply for the
            // short bands, which genuinely ride far off the mean heading.
            const int b = r % n_bands;
            const int j = r / n_bands;
            const float spread = (0.35f + 0.10f * float(b)) * across[j];
            float* row = &water_wave[r / 4].m[r % 4][0];
            row[0] = heading + spread;
            row[1] = wnum[b];
            row[2] = (kA / wnum[b]) * cap;

            // Carry the phase across the re-seed. The shader evaluates
            // k*dot(dir,xz) - omega*t + phi against an absolute clock, so a new omega on an old
            // t moves the crest by (d_omega * t) radians - tens of whole cycles once the level
            // has been up a few minutes, which reads as the surface flashing. Choosing phi so
            // that (-omega*t + phi) is unchanged makes the temporal term continuous by
            // construction; only the spatial k*x shift is left, and that reads as the sea
            // changing rather than as a cut.
            const float omega = _sqrt(9.81f * wnum[b]);
            const float phi0 = float(r) * 2.399963f; // golden angle: the crests never line up
            const float carry = water_seed_omega[r] > 0.f ? (omega - water_seed_omega[r]) * air.time : 0.f;
            row[3] = da_wrap_pi(phi0 + carry);
            water_seed_omega[r] = omega;
        }
        water_wave_count = float(n_rows);
    }

    water_sea.set(hs, lam, mss, U);
    water_body.set(water_mean_depth, X, 0.f, water_wave_count);

    // ---- Rain rate: the one number the whole rain system is parameterised on. ---------------
    // DA weathers author a 0..1 density, which says nothing physical. R = 25*density^1.5 puts a
    // full-density storm at 25 mm/h (heavy rain) and a drizzle at a fraction of a millimetre,
    // which is what the drop size distribution, the splash rate, the puddle fill rate and the
    // extinction below all want as their input.
    //
    // Only the liquid share falls as rain (da_precip, the season's phase); the rest is snow, which
    // thickens the haze far more per millimetre of water: ext += 2.5 * S^0.7, S in mm/h w.e., so a
    // millimetre an hour of snow closes the view to about a kilometre.
    const float rain_d = clampr(CurrentEnv.rain_density, 0.f, 1.f);
    const float liquid = clampr(da_precip().liquid, 0.f, 1.f);
    const float d15 = powf(rain_d, 1.5f);
    rain_rate_mmh = 25.f * d15 * liquid;
    const float snow_we = 2.5f * d15 * (1.f - liquid);
    rain_ext_km = (rain_rate_mmh > 0.f ? 0.312f * powf(rain_rate_mmh, 0.67f) : 0.f) +
        (snow_we > 0.f ? 2.5f * powf(snow_we, 0.7f) : 0.f);
    // Blowing snow: the wind lifts the loose snow off the ground; a blizzard closes the view to a couple of hundred
    // metres (docs/dead-air/WEATHER.md).
    if (da_climate_outdoors() && !bWFX)
    {
        const float drift = clampr(da_climate_state().drift, 0.f, 1.f);
        rain_ext_km += 10.f * drift * drift;
    }

    // ---- Camera against the baked field. ----------------------------------------------------
    // Nothing else knows whether the eye is under water: the surface is a forward pass and the
    // combine has no other way to ask. Levels with no field simply never go under. The column
    // test and not the bare field: the field alone put the camera under water in cellars and on
    // lower floors beneath a sheet that belongs to the pond outside or the storey above.
    const Fvector& eye = Device.vCameraPosition;
    float surf, bed;
    if (water_column_at(eye, surf, bed, &eye_probe))
    {
        eye_under_depth = surf - eye.y;
        eye_under_surface = surf;
    }
    else
    {
        eye_under_depth = 0.f;
        eye_under_surface = 0.f;
    }

    // ---- The ripple window. -----------------------------------------------------------------
    // Snapped to whole texels: a window that slides continuously resamples the field every
    // frame and smears it into mush (the known defect in OpenMW's version). Solved here so the
    // sim pass and every CPU consumer land on the same texel grid.
    // Against the size the target pair was actually created at, not the preset's wish.
    const int rip_texels = ps_r__water_ripple_active;
    if (rip_texels > 0)
    {
        const float texel = water_ripple_window / float(rip_texels);
        water_ripple_win.set(floorf(eye.x / texel + 0.5f) * texel, floorf(eye.z / texel + 0.5f) * texel,
            water_ripple_window, 1.f / float(rip_texels));
        water_ripple_speed = 0.6f;
    }
    else
    {
        water_ripple_win.set(0.f, 0.f, 0.f, 0.f);
        water_ripple_speed = 0.9f;
    }
}

// The impacts, the wakes and the sea of this frame's wind.
void CEnvironment::water_update(float delta)
{
    const float now = Device.fTimeGlobal;
    // ---- Water impact spots: simulate and pack for the puddle shader. ----------------------
    // Envelopes live on the CPU (the wind-motor pattern): the shader only draws what the
    // rows say, so every kind dies at zero amplitude by construction - no snap, ever.
    u32 wh_highest = 0;
    for (u32 i = 0; i < water_hit_count; ++i)
    {
        SWaterHit& h = water_hits[i];
        float amp = 0.f, ring_r = 0.f;
        if (h.used && h.kind == EWaterHit::ring)
        {
            // A ring on water lives until it is too faint to see, not for a number of seconds:
            // the crest thins as the circle grows - energy over the circumference and the
            // packet stretching as it disperses, together about 1/r - and viscosity takes a
            // minute to matter at these wavelengths. The slot's radius no longer ends it; it
            // sizes the splash. A ring the field carries runs at the field's own speed, so the
            // two fronts stay one front where the window ends; a blast the field never saw is
            // a bore and runs at 4.5.
            const float age = now - h.birth;
            const bool big = h.radius > 2.5f;
            const float speed = h.crater > 0.f ? water_ripple_speed : (big ? 4.5f : 0.9f);
            ring_r = speed * age;
            amp = expf(-age / 60.f) / (1.f + ring_r * 1.5f);
            if (amp < 0.02f)
                h.used = false;
        }
        else if (h.used)
        {
            // Drain: the blast threw the water out. Hold dry, then seep back - rain refills
            // it quickly, dry weather takes a minute and a half. The dark wet ground under
            // it stays untouched (the shader's damp term never sees the drain).
            const float age = now - h.birth;
            if (age <= 6.f)
                amp = 1.f;
            else
            {
                const float rain = clampr(CurrentEnv.rain_density, 0.f, 1.f);
                const float rate = rain > 0.05f ? (0.030f + 0.09f * rain) : (1.f / 90.f);
                amp = 1.f - (age - 6.f) * rate;
            }
            if (amp < 0.02f)
                h.used = false;
        }

        h.amp = amp;

        // Packed compactly, like the wind motors: the puddle shader walks exactly the live
        // count, not the highest used slot.
        if (!h.used)
            continue;
        const u32 row = wh_highest++;

        Fmatrix& P = water_hit_pos[row / 4];
        Fmatrix& A = water_hit_par[row / 4];
        float* prow = &P.m[row % 4][0];
        float* arow = &A.m[row % 4][0];
        prow[0] = h.pos.x; prow[1] = h.pos.y; prow[2] = h.pos.z; prow[3] = h.radius;
        arow[0] = amp;
        arow[1] = ring_r;
        arow[2] = (h.kind == EWaterHit::drain) ? 1.f : 0.f;
        arow[3] = h.crater;
    }
    for (u32 row = wh_highest; row < water_hit_count; ++row)
    {
        water_hit_pos[row / 4].m[row % 4][3] = 0.f;
        water_hit_par[row / 4].m[row % 4][0] = 0.f;
    }
    water_hit_active = float(wh_highest);

    // ---- Wading wakes: simulate and pack for the ripple field. -----------------------------
    // A wake is fed for as long as its source keeps moving through the water, so the envelope
    // here is a RELEASE and not a lifetime: while the source refreshes the slot the wake sits
    // at full strength, and once it stops it fades to zero in a fraction of a second. Computed
    // on the CPU for the same reason the impact slots are - a slot always dies at zero.
    u32 wk_highest = 0;
    for (u32 i = 0; i < u32(water_wake_count); ++i)
    {
        SWaterWake& w = water_wakes[i];
        if (!w.used)
            continue;

        // A foot lifting out of the water lets its trough go in a tenth of a second; the hold
        // before the fade only bridges a frame or two the feed may skip.
        constexpr float wake_release = 0.15f;
        const float idle = now - w.touched;
        const float fade = 1.f - clampr((idle - 0.05f) / wake_release, 0.f, 1.f);
        if (fade <= 0.f)
        {
            w.used = false;
            continue;
        }

        const u32 row = wk_highest++;
        Fmatrix& P = water_wake_pos[row / 4];
        Fmatrix& A = water_wake_par[row / 4];
        float* prow = &P.m[row % 4][0];
        float* arow = &A.m[row % 4][0];
        prow[0] = w.pos.x; prow[1] = w.pos.y; prow[2] = w.pos.z; prow[3] = w.radius;
        arow[0] = w.strength * fade;
        arow[1] = w.vel.x;
        arow[2] = w.vel.y;
        arow[3] = 0.f;
    }
    for (u32 row = wk_highest; row < u32(water_wake_count); ++row)
    {
        water_wake_pos[row / 4].m[row % 4][3] = 0.f;
        water_wake_par[row / 4].m[row % 4][0] = 0.f;
    }
    water_wake_active = float(wk_highest);

    // ---- The water model: the sea this wind has raised. -------------------------------------
    water_tick(delta);
}

env::WindDrive CEnvironment::wind_drive() const
{
    env::WindDrive drive;
    drive.velocity = CurrentEnv.wind_velocity;
    drive.direction = CurrentEnv.wind_direction;
    drive.rain_density = CurrentEnv.rain_density;
    // (A weather effect keeps the gale it is authored with.)
    if (da_climate_outdoors() && !bWFX)
        drive.climate_ms = std::max(da_climate_now().wind_ms, 0.f);
    drive.cycle = CurrentWeatherName;
    return drive;
}

void CEnvironment::Publish()
{
    env::EnvironmentFrame& next = env::next_frame();
    next.wind = wind.State();
    env::publish();
}

void CEnvironment::OnFrame()
{
    if (!g_pWorld)
        return;

    lerp();
    // What falls this frame (rain, sleet or snow), before the wind, the rain and the lightning read it.
    da_precip_tick(*this);

    float delta = Device.fTimeDelta;
    if (delta < 0.f || delta > 1.f)
        delta = 0.03f;
    wind.Update(wind_drive(), delta);
    water_update(delta);
    Publish();

    eff_LensFlare->OnFrame(CurrentEnv, fTimeFactor);
    eff_Thunderbolt->OnFrame(CurrentEnv);
    eff_Rain->OnFrame();
    if (eff_WindVeg)
        eff_WindVeg->OnFrame();
}
