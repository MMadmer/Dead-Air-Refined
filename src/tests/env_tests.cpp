// Copyright (c) 2026 Grizzly
// Released under the MIT licence, see License.txt
#include "xrEngine/stdafx.h"

#include "Include/xrRender/EnvironmentRender.h"
#include "Include/xrRender/LensFlareRender.h"
#include "Include/xrRender/RainRender.h"
#include "Include/xrRender/RenderFactory.h"
#include "Include/xrRender/ThunderboltDescRender.h"
#include "Include/xrRender/ThunderboltRender.h"
#include "xrEngine/Environment.h"
#include "xrEngine/IGame_Persistent.h"

#include "check.h"

namespace
{
// A renderer that draws nothing: the weather runs without a device.
struct NoEnvironmentRender final : IEnvironmentRender
{
    // What it was asked for last, and whether the pictures of it have come.
    inline static env::SkyPictures first, second, next;
    inline static bool announced{};
    inline static bool loaded{true};

    bool Show(const env::SkyPictures& a, const env::SkyPictures& b, const env::SkyPictures* c) override
    {
        first = a;
        second = b;
        announced = c != nullptr;
        next = c ? *c : env::SkyPictures{};
        return loaded;
    }
    void Clear() override { first = second = next = {}; }
    void RenderSky(const env::WeatherFrame&, CLensFlare&) override {}
    void RenderClouds(const env::WeatherFrame&) override {}
    particles_systems::library_interface const& particles_systems_library() override
    {
        return *static_cast<particles_systems::library_interface*>(nullptr);
    }
};

#define NO_CLASS(Class)                                  \
    I##Class* Create##Class() override { return nullptr; } \
    void Destroy##Class(I##Class*) override {}

struct NoRenderFactory final : IRenderFactory
{
    NO_CLASS(UISequenceVideoItem)
    NO_CLASS(UIShader)
    NO_CLASS(StatGraphRender)
#ifdef DEBUG
    NO_CLASS(ObjectSpaceRender)
#endif
    NO_CLASS(WallMarkArray)
    IEnvironmentRender* CreateEnvironmentRender() override { return xr_new<NoEnvironmentRender>(); }
    void DestroyEnvironmentRender(IEnvironmentRender* object) override { xr_delete(object); }
    NO_CLASS(RainRender)
    NO_CLASS(LensFlareRender)
    NO_CLASS(ImGuiRender)
    NO_CLASS(ThunderboltRender)
    NO_CLASS(ThunderboltDescRender)
    NO_CLASS(FlareRender)
    NO_CLASS(FontRender)
};
#undef NO_CLASS

void print(std::string& out, const char* format, ...)
{
    char text[512];
    va_list args;
    va_start(args, format);
    vsnprintf(text, sizeof(text), format, args);
    va_end(args);
    out += text;
}

// An environment of its own with a cycle of four hours drawn by hand, held for the length of a test.
struct Weather
{
    NoRenderFactory factory;
    CInifile settings{static_cast<pcstr>(nullptr), true, false, false};
    IRenderFactory* factory_before = GEnv.RenderFactory;
    CInifile const* settings_before = pSettingsGrizzly;
    xr_unique_ptr<CEnvironment> env;

    Weather()
    {
        GEnv.RenderFactory = &factory;
        pSettingsGrizzly = &settings;
        // (A folder of configs that is not there: every table of the services is its built-in one.)
        if (!FS.path_exist("$game_config$"))
            FS.append_path("$game_config$", "no_configs_for_a_test", nullptr, false);
        env = xr_make_unique<CEnvironment>();
        env->weather.now.use_dynamic_sun_dir = false;
        cycle("day", 0.f);
        cycle("storm", 1.f);
        env->weather.SetCycle("day");
    }
    ~Weather()
    {
        env->unload();
        env.reset();
        GEnv.RenderFactory = factory_before;
        pSettingsGrizzly = settings_before;
    }

    static CEnvDescriptor* key(const char* name, float hour, float k)
    {
        auto* d = xr_new<CEnvDescriptor>(shared_str(name));
        d->exec_time = d->exec_time_loaded = hour * 3600.f;
        d->sky_texture_name = name;
        d->sky_texture_env_name = name;
        d->clouds_texture_name = name;
        d->clouds_color.set(0.1f * k, 0.2f, 0.3f, 0.2f + 0.1f * k);
        d->clouds_rotation = 0.1f * k;
        d->sky_color.set(0.5f, 0.1f * k, 0.2f);
        d->sky_rotation = 0.2f * k;
        d->far_plane = 500.f + 50.f * k;
        d->fog_color.set(0.1f, 0.1f * k, 0.3f);
        d->fog_density = 0.1f * k;
        d->fog_distance = 300.f + 20.f * k;
        d->rain_density = std::min(0.15f * k, 1.f);
        d->rain_color.set(0.3f, 0.03f * k, 0.1f);
        d->bolt_period = 5.f + k;
        d->bolt_duration = 0.1f * k;
        d->wind_velocity = 60.f * k;
        d->wind_direction = 0.3f * k;
        d->ambient.set(0.01f * k, 0.02f, 0.03f);
        d->hemi_color.set(0.1f * k, 0.2f, 0.3f, 0.4f);
        d->sun_color.set(0.5f, 0.05f * k, 0.6f);
        d->sun_dir.setHP(0.2f * k, -0.3f - 0.1f * k);
        d->sun_azimuth = 0.1f * k;
        d->m_fSunShaftsIntensity = 0.1f * k;
        d->m_fWaterIntensity = 1.f - 0.1f * k;
        return d;
    }

    void cycle(const char* name, float base)
    {
        auto& keys = env->weather.cycles[name];
        keys.push_back(key("00:00:00", 0.f, base + 0.f));
        keys.push_back(key("06:30:00", 6.5f, base + 1.f));
        keys.push_back(key("13:00:00", 13.f, base + 3.f));
        keys.push_back(key("21:00:00", 21.f, base + 2.f));
    }
};
} // namespace

// The mix of a cycle over a day and a half, a change of the cycle and a jump of the clock among it.
TEST(env, weather_mix)
{
    Weather w;
    CEnvironment& env = *w.env;
    CEnvModifier& m = env.weather.modifiers.emplace_back();
    m.position.set(0.f, 0.f, 0.f);
    m.radius = 100.f;
    m.power = 0.5f;
    m.far_plane = 50.f;
    m.fog_color.set(0.2f, 0.f, 0.f);
    m.fog_density = 0.1f;
    m.ambient.set(0.1f, 0.f, 0.f);
    m.sky_color.set(0.f, 0.1f, 0.f);
    m.hemi_color.set(0.f, 0.f, 0.1f);
    m.use_flags.assign(0xffff);

    std::string text;
    float clock = 3600.f;
    for (int i = 0; i < 150; ++i, clock += 870.f)
    {
        if (i == 60)
            env.weather.SetCycle("storm");
        if (i == 100)
            clock += 6.f * 3600.f;
        while (clock >= DAY_LENGTH)
            clock -= DAY_LENGTH;
        Device.vCameraPosition.set(float(i) * 2.f, 0.f, 0.f);
        env.weather.SetClock(clock, 10.f);
        env.Mix();
        const CEnvDescriptorMixer& e = env.weather.now;
        print(text, "%.0f %.4f %.1f | %.4f %.4f %.4f %.4f %.4f | %.4f %.4f %.4f %.4f | %.2f %.4f %.4f %.3f %.3f %.3f", env.weather.Clock(),
            e.weight, e.exec_time, e.clouds_color.x, e.clouds_color.y, e.clouds_color.z, e.clouds_color.w, e.clouds_rotation,
            e.sky_color.x, e.sky_color.y, e.sky_color.z, e.sky_rotation, e.far_plane, e.fog_color.x, e.fog_color.y, e.fog_density,
            e.fog_near, e.fog_far);
        print(text, " | %.4f %.4f %.3f %.3f %.3f %.4f | %.4f %.4f %.4f %.4f | %.4f %.4f | %.4f %.4f %.4f | %.4f %.4f | %.4f %.4f\n", e.rain_density,
            e.rain_color.y, e.bolt_period, e.bolt_duration, e.wind_velocity, e.wind_direction, e.ambient.x, e.hemi_color.x, e.hemi_color.y,
            e.hemi_color.z, e.sun_color.x, e.sun_color.y, e.sun_dir.x, e.sun_dir.y, e.sun_dir.z, e.m_fSunShaftsIntensity,
            e.m_fWaterIntensity, e.env_color.x, e.env_color.z);
    }
    tests::golden("env/weather_mix.txt", text);
}

// The sky's pictures: the next ones are announced shortly before their hour, and while new ones are on their way the sky
// stands where it stood.
TEST(env, sky_waits_for_its_pictures)
{
    Weather w;
    CEnvironment& env = *w.env;
    using Render = NoEnvironmentRender;
    Render::loaded = true;

    // Ten seconds of the day a second: half an hour before 06:30 is three minutes, a hundred seconds of the day are ten.
    env.weather.SetClock(6.f * 3600.f, 10.f);
    env.Mix();
    CHECK(Render::first.sky == shared_str("00:00:00") && Render::second.sky == shared_str("06:30:00"));
    CHECK(!Render::announced);
    env.weather.SetClock(6.5f * 3600.f - 100.f, 10.f);
    env.Mix();
    CHECK(Render::announced && Render::next.sky == shared_str("13:00:00"));
    const float before = env.sky.Weight();
    CHECK(before == env.weather.now.weight && before > 0.99f);

    Render::loaded = false;
    env.weather.SetClock(6.5f * 3600.f + 400.f, 10.f);
    env.Mix();
    CHECK(Render::second.sky == shared_str("13:00:00"));
    CHECK(env.weather.now.weight < 0.1f && env.sky.Weight() == before);
    Render::loaded = true;
    env.Mix();
    CHECK(env.sky.Weight() == env.weather.now.weight);
}

// The wind, its sources and the water it moves over two minutes of a pinned seed.
TEST(env, wind_and_water)
{
    Weather w;
    CEnvironment& env = *w.env;

    env::WaterMap map;
    map.bodies.resize(2);
    map.bodies[0].extent.set(-60.f, -1.f, -20.f, 40.f, 0.f, 90.f);
    map.bodies[0].depth = 2.f;
    map.bodies[1].extent.set(200.f, -1.f, 200.f, 260.f, 0.f, 230.f);
    map.bodies[1].depth = 0.7f;

    constexpr int dim = env::WaterMap::dim;
    map.texels.resize(size_t(dim) * dim);
    map.fill.resize(size_t(dim) * dim);
    map.flow.resize(size_t(dim) * dim);
    for (int z = 0; z < dim; ++z)
        for (int x = 0; x < dim; ++x)
        {
            env::WaterMap::Texel& t = map.texels[size_t(z) * dim + x];
            t.surface = -1.f + 0.001f * float(x);
            t.bed = -3.f + 0.002f * float(z);
            t.shore = float((x * 7 + z) % 32);
            t.mask = (x / 8 + z / 8) % 3 ? 1 : 0;
            map.fill[size_t(z) * dim + x] = float((x + 3 * z) % 11) / 11.f;
            map.flow[size_t(z) * dim + x] = x > 512 ? env::WaterMap::class_running : u8(0);
        }
    map.bounds.set(-256.f, -5.f, -256.f, 256.f, 5.f, 256.f);
    env::Water& water = env.water;
    water.SetMap(std::move(map));

    env.weather.SetClock(9.f * 3600.f, 10.f);
    env.Mix();
    env::Wind& wind = env.wind;
    wind.Step(env.wind_drive(), 0.5f, 0.f);
    wind.Reseed(123.5f);

    tests::Random random;
    std::string text;
    Device.fTimeGlobal = 100.f;
    Device.vCameraPosition.set(5.f, 1.7f, 5.f);
    for (int i = 0; i < 4800; ++i)
    {
        Device.fTimeDelta = i % 5 == 4 ? 0.031f : 0.0247f;
        Device.fTimeGlobal += Device.fTimeDelta;
        if (i % 40 == 0)
        {
            env.weather.SetClock(9.f * 3600.f + float(i) * 6.f, 10.f);
            env.Mix();
        }
        if (i == 2000)
            env.weather.SetCycle("storm");
        const float t = float(i) * 0.02f;
        wind.Press({5.f + t, 0.f, 5.f}, 0.6f, 1.f, true);
        if (i % 3 == 0)
            for (int n = 0; n < 7; ++n)
                wind.Press({float(n) * 3.f - 8.f, 0.f, 12.f + t}, 0.6f, 1.f);
        if (i % 500 == 250)
            wind.Impulse({12.f, 0.f, 8.f}, 8.f, 1.15f);
        if (i % 170 < 12)
            wind.Shot({5.f, 1.5f, 5.f}, {0.8f, 0.1f, 0.59f}, 40.f, 0.6f);
        if (i % 90 == 10)
            water.Ring({float(i % 13), 0.f, float(i % 7)}, 1.2f + float(i % 4));
        if (i % 1300 == 700)
            water.Drain({3.f, 0.f, 4.f}, 3.f);
        if (i % 600 < 400)
            water.Wake({5.f + t, -0.2f, 6.f}, 0.1f, 0.8f, {0.7f, 0.1f}, 17);

        const float delta = Device.fTimeDelta;
        wind.Step(env.wind_drive(), 0.5f + 0.4f * sinf(float(i) * 0.05f), delta);
        water.Update(wind.State(), env.weather.now.rain_density, delta);
        if (i % 60)
            continue;

        const env::WindFrame& air = wind.State();
        const env::WaterFrame& now = water.State();
        float rain_mmh, extinction;
        da_precip_rate(clampr(env.weather.now.rain_density, 0.f, 1.f), 1.f, 0.f, rain_mmh, extinction);

        print(text, "%d wind %.4f %.4f %.4f %.4f %.4f %.4f %.4f | %.3f %.3f %.4f %.3f %.4f %.4f %.3f %.4f %.4f\n", i, air.dir,
            air.dir_aloft, air.norm, air.var, air.gust, air.gust_smooth, air.gust_event, air.field_ofs.x, air.field_ofs.y, air.tree_phase,
            air.cloud_run, air.puddle_run_rain, air.puddle_run_wind, air.time, air.aloft_ms, air.base);
        for (u32 row = 0; row < air.motors; ++row)
        {
            const float* p = air.motor_pos[row / 4].m[row % 4];
            const float* a = air.motor_par[row / 4].m[row % 4];
            print(text, " motor %.2f %.2f %.2f %.2f / %.4f %.4f %.4f %.4f\n", p[0], p[1], p[2], p[3], a[0], a[1], a[2], a[3]);
        }
        for (u32 row = 0; row < now.hits; ++row)
        {
            const float* p = now.hit_pos[row / 4].m[row % 4];
            const float* a = now.hit_par[row / 4].m[row % 4];
            print(text, " hit %.2f %.2f %.2f %.2f / %.4f %.4f %.1f %.4f\n", p[0], p[1], p[2], p[3], a[0], a[1], a[2], a[3]);
        }
        for (u32 row = 0; row < now.wakes; ++row)
        {
            const float* p = now.wake_pos[row / 4].m[row % 4];
            const float* a = now.wake_par[row / 4].m[row % 4];
            print(text, " wake %.2f %.2f %.2f %.2f / %.4f %.4f %.4f\n", p[0], p[1], p[2], p[3], a[0], a[1], a[2]);
        }
        print(text, " sea %.4f %.4f %.5f %.3f | %.2f %.1f %.0f | rain %.3f %.4f\n", now.sea.x, now.sea.y, now.sea.z,
            now.sea.w, now.body.x, now.body.y, now.body.w, rain_mmh, extinction);
        for (int r = 0; r < 8; r += 3)
        {
            const float* v = now.wave[r / 4].m[r % 4];
            print(text, " wave %.4f %.3f %.5f %.4f\n", v[0], v[1], v[2], v[3]);
        }
        for (int n = 0; n < 3; ++n)
        {
            const Fvector p{random(-40.f, 60.f), random(-3.f, 1.f), random(-40.f, 60.f)};
            const Fvector all = air.At(p, 1.5f), far_ones = air.At(p, 4.f, false);
            float surface = 0.f, bed = 0.f;
            const bool wet = now.map->At(p, surface, bed);
            print(text, " at %.4f %.4f | %.4f %.4f | %.4f %.4f | %d %.3f %.3f %.1f %d %.4f\n", all.x, all.z, far_ones.x, far_ones.z,
                air.MotorsShakeAt(p), air.FieldAt(p.x, p.z), wet, surface, bed, now.map->ShoreDistance(p),
                now.map->FlowingAt(p), now.map->FillAt(p));
        }
    }
    tests::golden("env/wind_and_water.txt", text);
}
