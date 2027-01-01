// Copyright (c) 2026 Grizzly
// Released under the MIT licence, see License.txt

// The weather: the mix of two cycles, sources of wind, the air under a roof and the water are held to their goldens; the sky
// waits for its pictures.

#include "xrEngine/stdafx.h"

#include "Include/xrRender/EnvironmentRender.h"
#include "Include/xrRender/LensFlareRender.h"
#include "Include/xrRender/RenderFactory.h"
#include "Include/xrRender/ThunderboltRender.h"
#include "xrEngine/Environment.h"
#include "xrEngine/IGame_Persistent.h"
#include "xrEngine/LightAnimLibrary.h"
#include "xrEngine/Rain.h"
#include "xrEngine/da_particle_suppress.h"
#include "xrEngine/env/Lightning.h"
#include "xrEngine/env/SunLight.h"

#include "check.h"

extern int ps_r__water_waves;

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
};

#define NO_CLASS(Class)                                  \
    I##Class* Create##Class() override { return nullptr; } \
    void Destroy##Class(I##Class*) override {}

struct NoRenderFactory final : IRenderFactory
{
    NO_CLASS(UISequenceVideoItem)
    NO_CLASS(UIShader)
    NO_CLASS(StatGraphRender)
    NO_CLASS(WallMarkArray)
    IEnvironmentRender* CreateEnvironmentRender() override { return xr_new<NoEnvironmentRender>(); }
    void DestroyEnvironmentRender(IEnvironmentRender* object) override { xr_delete(object); }
    NO_CLASS(LensFlareRender)
    NO_CLASS(ImGuiRender)
    NO_CLASS(ThunderboltRender)
    NO_CLASS(FlareRender)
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
        for (CEnvDescriptor* drawn : keys)
            drawn->sky_time = drawn->exec_time_loaded;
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

namespace
{
// A storm that comes from the west at 100 m/s: half an hour of the game's clock, its tracks in each of their forms.
void write_storm(CInifile& config)
{
    config.w_string("timeline", "length", "00:30:00");
    config.w_string("timeline", "from", "270");
    config.w_string("timeline", "speed", "100");
    config.w_string("phases", "blow", "00:20:00");
    config.w_string("phases", "approach", "00:00:00");
    config.w_string("phases", "decay", "00:25:00");
    config.w_string("track_wind", "approach", "0, 12");
    config.w_string("track_wind", "blow", "20");
    config.w_string("track_wind", "decay", "20, 5, 0");
    config.w_string("track_clouds", "approach", "0:0, 0.5:1");
    config.w_string("track_rain", "blow", "0.9");
    config.w_string("track_dose", "blow", "3");
    config.w_string("track_dose", "nowhere", "7");
}
} // namespace

// A timeline is read whatever the order of its phases is, holds, spreads and places the values of its tracks, and comes to
// a place down its way so much later.
TEST(env, timeline)
{
    Weather w;
    CInifile config(static_cast<pcstr>(nullptr), false, false, false);
    write_storm(config);
    env::Timeline storm;
    CHECK(!storm);
    storm.Load(config, w.env->weather, "storm", 0.f);
    CHECK(bool(storm));
    CHECK_NEAR(storm.Length(), 1800.f, 1e-3f);

    CHECK(!storm.At(-1.f));
    CHECK(storm.At(0.f) && storm.At(0.f)->name == "approach");
    CHECK(storm.At(1199.f) && storm.At(1199.f)->name == "approach");
    CHECK(storm.At(1200.f) && storm.At(1200.f)->name == "blow");
    CHECK(storm.At(1799.f) && storm.At(1799.f)->name == "decay");
    CHECK(!storm.At(1800.f));
    CHECK(storm.Find("blow") && storm.Find("blow")->end == 1500.f);
    CHECK(!storm.Find("nowhere"));

    const struct
    {
        float time, wind, clouds, rain, dose;
    } moments[] = {{-60.f, 0.f, 0.f, 0.f, 0.f}, {300.f, 3.f, 0.5f, 0.f, 0.f}, {600.f, 6.f, 1.f, 0.f, 0.f}, {1100.f, 11.f, 1.f, 0.f, 0.f},
        {1200.f, 20.f, 0.f, 0.9f, 3.f}, {1400.f, 20.f, 0.f, 0.9f, 3.f}, {1575.f, 12.5f, 0.f, 0.f, 0.f}, {1650.f, 5.f, 0.f, 0.f, 0.f},
        {3600.f, 0.f, 0.f, 0.f, 0.f}};
    for (const auto& at : moments)
    {
        CHECK_NEAR(storm.Value(env::Timeline::wind, at.time), at.wind, 1e-3f, "at %.0f", at.time);
        CHECK_NEAR(storm.Value("wind", at.time), at.wind, 1e-3f, "at %.0f", at.time);
        CHECK_NEAR(storm.Value(env::Timeline::clouds, at.time), at.clouds, 1e-3f, "at %.0f", at.time);
        CHECK_NEAR(storm.Value(env::Timeline::rain, at.time), at.rain, 1e-3f, "at %.0f", at.time);
        CHECK_NEAR(storm.Value("dose", at.time), at.dose, 1e-3f, "at %.0f", at.time);
    }
    CHECK(storm.Value(env::Timeline::haze, 1300.f) == 0.f);
    CHECK(storm.Value("fear", 1300.f) == 0.f);

    CHECK_NEAR(storm.Way().x, 1.f, 1e-4f);
    CHECK_NEAR(storm.Delay({300.f, 5.f, 900.f}), 3.f, 1e-3f);

    // What the editor's window writes is what was read.
    CInifile written(static_cast<pcstr>(nullptr), false, false, false);
    storm.Save(written);
    env::Timeline again;
    again.Load(written, w.env->weather, "storm", 0.f);
    CHECK(again.Length() == storm.Length() && again.Delay({300.f, 5.f, 900.f}) == storm.Delay({300.f, 5.f, 900.f}));
    CHECK(again.Value("wind", 1575.f) == storm.Value("wind", 1575.f) && again.Value("dose", 1300.f) == storm.Value("dose", 1300.f));
}

// An effect of a timeline alone goes over the cycle: the sky's keys stay the cycle's, a cycle set meanwhile takes over
// under it, it ends by itself, and one that a loaded game goes on with stands where it stood.
TEST(env, timeline_over_a_cycle)
{
    Weather w;
    CEnvironment& env = *w.env;
    env::Weather& weather = env.weather;
    CInifile config(static_cast<pcstr>(nullptr), false, false, false);
    write_storm(config);
    weather.effects["storm_from_the_west"].timeline.Load(config, weather, "storm_from_the_west", 0.f);
    Device.vCameraPosition.set(0.f, 0.f, 0.f);

    float clock = 10.f * 3600.f;
    const auto step = [&](float seconds)
    {
        clock += seconds;
        weather.SetClock(clock, 10.f);
        env.Mix();
    };
    step(0.f);
    CHECK(weather.now.front.wind_ms == 0.f && !weather.Storm());

    CHECK(weather.PlayEffect("storm_from_the_west"));
    CHECK(!weather.PlayEffect("storm_from_the_west"));
    CHECK(weather.EffectPlays() && !weather.EffectRules() && weather.Storm());
    CHECK(weather.Name() == "storm_from_the_west" && weather.CycleName() == "day");
    CHECK_NEAR(weather.EffectTimeLeft(), 1900.f, 0.1f);
    CHECK_NEAR(weather.StormTime(Device.vCameraPosition), -50.f, 0.1f);

    // It comes from the west: the deck closes there first.
    step(350.f);
    CHECK_NEAR(weather.StormTime(Device.vCameraPosition), 300.f, 0.1f);
    const env::FrontFrame& front = weather.now.front;
    CHECK_NEAR(front.wind_ms, 3.f, 0.01f);
    CHECK_NEAR(front.way.x, 1.f, 1e-4f);
    const float deck[] = {1.f, 0.8333f, 0.1667f, 0.f};
    for (size_t i = 0; i < front.clouds.size(); ++i)
        CHECK_NEAR(front.clouds[i], deck[i], 1e-3f, "place %u of the front", u32(i));
    CHECK(weather.pair[0]->exec_time == 6.5f * 3600.f && weather.pair[1]->exec_time == 13.f * 3600.f);
    CHECK(weather.now.rain_density < 0.5f);

    step(1000.f);
    CHECK_NEAR(front.wind_ms, 20.f, 0.01f);
    CHECK(weather.now.rain_density == 0.9f && weather.now.wetness >= 0.9f);

    weather.SetCycle("storm");
    CHECK(weather.EffectPlays() && weather.Name() == "storm_from_the_west" && weather.CycleName() == "storm");

    const float left = weather.EffectTimeLeft(), wind = front.wind_ms;
    weather.StopEffect();
    CHECK(!weather.EffectPlays() && weather.Name() == "storm");
    step(0.f);
    CHECK(front.wind_ms == 0.f);
    CHECK(weather.PlayEffectFrom("storm_from_the_west", left));
    step(0.f);
    CHECK_NEAR(front.wind_ms, wind, 1e-3f);

    for (int i = 0; i < 40; ++i)
        step(20.f);
    CHECK(!weather.EffectPlays() && weather.Name() == "storm" && front.wind_ms == 0.f);
}

// A cycle laid over the weather hides what is set beneath it and gives that back. The climate drives the sky while the cycle
// it set is the weather's.
TEST(env, a_laid_cycle_gives_the_weather_back)
{
    Weather w;
    CEnvironment& env = *w.env;
    env::Weather& weather = env.weather;
    weather.SetClock(10.f * 3600.f, 10.f);
    env.Mix();

    env.LayCycle("storm");
    CHECK(weather.Name() == "storm" && weather.CycleName() == "storm");
    env.LayCycle({});
    CHECK(weather.Name() == "day" && weather.CycleName() == "day");

    env.LayCycle("day");
    weather.SetCycle("storm");
    weather.SetClimateCycle("storm");
    CHECK(weather.Name() == "day" && weather.CycleName() == "day" && weather.ClimateDrives());
    env.LayCycle({});
    CHECK(weather.Name() == "storm" && weather.CycleName() == "storm");

    weather.SetCycle("day");
    CHECK(!weather.ClimateDrives() && weather.ClimateCycle() == "storm");
}

// A leap of the clock carries an effect with keys along: it goes on from where it stood.
TEST(env, a_leap_carries_an_effect_along)
{
    Weather w;
    env::Weather& weather = w.env->weather;
    auto& keys = weather.effects["blowout"];
    for (const float minutes : {0.f, 0.f, 10.f, 20.f})
        keys.push_back(Weather::key("sky", minutes / 60.f, 4.f + 0.1f * minutes));
    keys.push_back(Weather::key("sky", 24.f, 1.f));

    float clock = 10.f * 3600.f;
    const auto step = [&](float seconds)
    {
        clock += seconds;
        weather.SetClock(clock, 10.f);
        w.env->Mix();
    };
    step(0.f);
    CHECK(weather.PlayEffect("blowout"));
    for (int i = 0; i < 30; ++i)
        step(20.f);
    const float left = weather.EffectTimeLeft(), sky = weather.now.sky_color.y;

    weather.Skip(3.f * 3600.f);
    step(3.f * 3600.f);
    CHECK_NEAR(weather.EffectTimeLeft(), left, 0.1f);
    CHECK_NEAR(weather.now.sky_color.y, sky, 1e-3f);
    for (int i = 0; i < 40; ++i)
        step(20.f);
    CHECK(!weather.EffectPlays() && weather.Name() == "day");
}

// The phases of an effect that has a sky of its own change nothing of what its keys say.
TEST(env, phases_change_no_weather)
{
    const auto run = [](bool phases)
    {
        Weather w;
        env::Weather& weather = w.env->weather;
        auto& keys = weather.effects["blowout"];
        for (const float minutes : {0.f, 0.f, 10.f, 20.f})
            keys.push_back(Weather::key("sky", minutes / 60.f, 4.f + 0.1f * minutes));
        keys.push_back(Weather::key("sky", 24.f, 1.f));
        if (phases)
        {
            CInifile config(static_cast<pcstr>(nullptr), false, false, false);
            config.w_string("phases", "approach", "00:00:00");
            config.w_string("phases", "impact", "00:07:00");
            keys.timeline.Load(config, weather, "blowout", 1200.f);
        }
        std::string text;
        float clock = 10.f * 3600.f;
        weather.SetClock(clock, 10.f);
        w.env->Mix();
        weather.PlayEffect("blowout");
        for (int i = 0; i < 70; ++i, clock += 20.f)
        {
            weather.SetClock(clock, 10.f);
            w.env->Mix();
            const CEnvDescriptorMixer& e = weather.now;
            print(text, "%s %.1f %.5f %.5f %.5f %.5f %.5f %.5f %.5f %.5f\n", weather.Name().c_str(), weather.EffectTimeLeft(), e.sky_color.y,
                e.fog_color.y, e.fog_distance, e.rain_density, e.wetness, e.wind_velocity, e.bolt_period, e.sun_color.y);
        }
        CHECK(!weather.EffectPlays());
        return text;
    };
    CHECK(run(false) == run(true));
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

// What a cycle's sky was painted for goes with its key: an effect goes into its own skies and out of them over a copy of the
// cycle's, and only its own are no hour's.
TEST(env, the_hour_a_sky_was_painted_for)
{
    Weather w;
    env::Weather& weather = w.env->weather;
    auto& effect = weather.effects["blowout"];
    for (const float minutes : {0.f, 0.f, 10.f, 20.f})
        effect.push_back(Weather::key("sky", minutes / 60.f, 4.f));
    effect.push_back(Weather::key("sky", 24.f, 1.f));

    float clock = 10.f * 3600.f;
    weather.SetClock(clock, 10.f);
    w.env->Mix();
    CHECK(weather.pair[0]->sky_time == 6.5f * 3600.f && weather.pair[1]->sky_time == 13.f * 3600.f);
    CHECK(weather.PlayEffect("blowout"));
    bool own = false;
    for (int i = 0; i < 70; ++i, clock += 20.f)
    {
        weather.SetClock(clock, 10.f);
        w.env->Mix();
        for (const CEnvDescriptor* key : weather.pair)
        {
            const bool of_effect = key->sky_texture_name == shared_str("sky");
            own |= of_effect;
            CHECK(of_effect == (key->sky_time < 0.f), "at %d", i);
        }
    }
    CHECK(own && !weather.EffectPlays());
}

// The day the cycles were drawn for, and what the air takes of a sun's light on it.
TEST(env, painted_sun)
{
    const auto height = [](float hour) { return rad2deg(da_sky_painted_height(hour * 3600.f).value_or(-PI)); };
    CHECK(!da_sky_painted_height(-1.f) && !da_sky_painted_height(4.f * 3600.f) && !da_sky_painted_height(22.f * 3600.f));
    CHECK_NEAR(height(6.25f), -0.83f, 0.1f);
    CHECK_NEAR(height(19.92f), -0.83f, 0.1f);
    CHECK_NEAR(height(13.085f), 47.56f, 0.01f);
    CHECK_NEAR(height(9.f), height(17.17f), 0.1f);

    // The stock sun is highest on its summer day soon after two, and its light is out a degree over the horizon.
    const SDaSun noon = env::stock_sun(14.1f * 3600.f, 0.f);
    CHECK(noon.elevation > deg2rad(60.f) && noon.elevation < deg2rad(64.f));
    CHECK(env::held_over_horizon(noon).second == 1.f);
    const auto [low, light] = env::held_over_horizon({1.f, deg2rad(-10.f)});
    CHECK_NEAR(std::asin(-low.y), deg2rad(1.f), 1e-4f);
    CHECK(light == 0.f);

    const Fvector3 written{0.8f, 0.7f, 0.6f};
    const auto brightness = [](const Fvector3& color) { return 0.2126f * color.x + 0.7152f * color.y + 0.0722f * color.z; };
    const Fvector3 none = env::through_air(written, std::nullopt, 0.1f);
    CHECK(none.x == written.x && none.y == written.y && none.z == written.z);
    const float painted = deg2rad(48.f);
    const Fvector3 same = env::through_air(written, painted, painted);
    CHECK_NEAR(same.z, written.z, 1e-5f);
    float blue = 1.f;
    for (const float degrees : {48.f, 30.f, 15.f, 8.f})
    {
        const Fvector3 seen = env::through_air(written, painted, deg2rad(degrees));
        CHECK_NEAR(brightness(seen), brightness(written), 1e-4f, "%.0f degrees", degrees);
        CHECK(seen.z / seen.x <= blue, "%.0f degrees", degrees);
        blue = seen.z / seen.x;
    }
    CHECK(blue < 0.6f);
    const Fvector3 dark = env::through_air({0.f, 0.f, 0.f}, painted, 0.f);
    CHECK(dark.x == 0.f && dark.y == 0.f && dark.z == 0.f);
}

// The wind, its sources and the water it moves over two minutes of a pinned seed.
namespace
{
// A level of a few boxes: the material 1 is leaves.
struct Blocks
{
    xr_vector<Fvector> vertices;
    xr_vector<CDB::TRI> triangles;

    void quad(const Fvector& a, const Fvector& b, const Fvector& c, const Fvector& d, u32 material)
    {
        const u32 first = u32(vertices.size());
        vertices.insert(vertices.end(), {a, b, c, d});
        for (const auto [i, j, k] : {std::tuple{0u, 1u, 2u}, std::tuple{0u, 2u, 3u}})
        {
            CDB::TRI triangle{};
            triangle.verts[0] = first + i;
            triangle.verts[1] = first + j;
            triangle.verts[2] = first + k;
            triangle.face.material = material;
            triangles.push_back(triangle);
        }
    }
    void box(const Fvector& lo, const Fvector& hi, u32 material = 0)
    {
        quad({lo.x, hi.y, lo.z}, {lo.x, hi.y, hi.z}, {hi.x, hi.y, hi.z}, {hi.x, hi.y, lo.z}, material);
        quad({lo.x, lo.y, lo.z}, {hi.x, lo.y, lo.z}, {hi.x, lo.y, hi.z}, {lo.x, lo.y, hi.z}, material);
        quad({lo.x, lo.y, lo.z}, {lo.x, hi.y, lo.z}, {hi.x, hi.y, lo.z}, {hi.x, lo.y, lo.z}, material);
        quad({lo.x, lo.y, hi.z}, {hi.x, lo.y, hi.z}, {hi.x, hi.y, hi.z}, {lo.x, hi.y, hi.z}, material);
        quad({lo.x, lo.y, lo.z}, {lo.x, lo.y, hi.z}, {lo.x, hi.y, hi.z}, {lo.x, hi.y, lo.z}, material);
        quad({hi.x, lo.y, lo.z}, {hi.x, hi.y, lo.z}, {hi.x, hi.y, hi.z}, {hi.x, lo.y, hi.z}, material);
    }
};
} // namespace

// Under a roof, on it and beside it; in the lee of a wall and in front of it; behind a bridge, under a tree, under a bank.
TEST(env, openness)
{
    using Kind = env::OpennessSource::Kind;
    Blocks level;
    level.box({0.f, -1.f, 0.f}, {60.f, 0.f, 60.f});
    level.box({10.f, 3.f, 10.f}, {20.f, 3.2f, 20.f});
    level.box({10.f, 0.f, 40.f}, {50.f, 4.f, 40.2f});
    level.box({30.f, 4.f, 10.f}, {50.f, 4.4f, 14.f});
    level.box({3.f, 4.f, 48.f}, {11.f, 9.f, 56.f}, 1);
    level.box({54.f, 0.5f, 30.f}, {59.f, 2.5f, 30.1f});
    level.box({54.f, 2.5f, 20.f}, {59.f, 4.5f, 20.1f});

    env::OpennessMap map;
    CHECK(!map.Valid());
    env::OpennessSource source;
    source.vertices = level.vertices.data();
    source.triangles = level.triangles.data();
    source.count = u32(level.triangles.size());
    source.bounds.set({0.f, -1.f, 0.f}, {60.f, 9.f, 60.f});
    source.kinds = {Kind::solid, Kind::crown};
    map.Bake(source);
    CHECK(map.Valid());
    env::OpennessFrame open;
    CHECK(open.Sky({5.f, 0.f, 5.f}) == 0.f);
    open.map = &map;

    CHECK(open.Sky({5.f, 0.f, 5.f}) == 1.f);
    CHECK(open.Sky({15.f, 0.f, 15.f}) == 0.f);
    CHECK(open.Sky({15.f, 3.2f, 15.f}) == 1.f);
    CHECK(open.Sky({7.f, 0.f, 52.f}) == 1.f);
    CHECK(open.Sky({-20.f, 0.f, 5.f}) == 1.f);
    const float eave = open.Sky({10.f - 0.25f * map.texel, 0.f, 15.f});
    CHECK_NEAR(eave, 0.5f, 0.5f, "at the eave");

    // The wind blows along +z.
    CHECK_NEAR(open.Wind({5.f, 0.f, 5.f}, 0.f), 1.f, 1e-3f, "in the open");
    CHECK_NEAR(open.Wind({15.f, 0.f, 15.f}, 0.f), 0.f, 1e-3f, "under the roof");
    CHECK_NEAR(open.Wind({30.f, 0.f, 43.f}, 0.f), 0.35f, 1e-3f, "in the lee of the wall");
    CHECK_NEAR(open.Wind({30.f, 0.f, 37.f}, 0.f), 1.f, 1e-3f, "in front of the wall");
    CHECK_NEAR(open.Wind({30.f, 0.f, 37.f}, PI), 0.35f, 1e-3f, "in front of it with the wind turned");
    CHECK_NEAR(open.Wind({40.f, 0.f, 17.f}, 0.f), 1.f, 1e-3f, "behind the bridge");
    CHECK_NEAR(open.Wind({40.f, 0.f, 15.f}, 0.f), 1.f, 1e-3f, "beside the bridge");
    CHECK_NEAR(open.Wind({7.f, 0.f, 52.f}, 0.f), 0.45f, 1e-3f, "under the tree");
    CHECK_NEAR(open.Wind({57.f, 0.f, 33.f}, 0.f), 0.35f, 1e-3f, "behind a fence on legs");
    CHECK_NEAR(open.Wind({57.f, 0.f, 23.f}, 0.f), 1.f, 1e-3f, "behind a sign over the head");
}

TEST(env, the_light_on_an_object_tells_how_open_its_place_is)
{
    // +X, +Y, +Z, -X, -Y, -Z.
    constexpr size_t faces = 6, from_below = 4;
    for (size_t face = 0; face < faces; ++face)
    {
        float cube[faces]{0.01f, 0.01f, 0.01f, 0.01f, 0.01f, 0.01f};
        cube[face] = 0.6f;
        CHECK_NEAR(da_rain::openness_by_light(cube), face == from_below ? 0.01f : 0.6f, 1e-6f, "the face %zu", face);
    }

    constexpr float by_a_lamp[faces]{0.f, 1.7f, 0.f, 0.f, 0.f, 0.f};
    constexpr float in_the_dark[faces]{};
    CHECK(da_rain::openness_by_light(by_a_lamp) == 1.f && da_rain::openness_by_light(in_the_dark) == 0.f);
}

// What the water on the ground asks: the ground beside what stands on it, and the shade of a wall by the hour.
TEST(env, open_ground_and_the_sun)
{
    using Kind = env::OpennessSource::Kind;
    Blocks level;
    level.box({0.f, -1.f, 0.f}, {60.f, 0.f, 60.f});
    level.box({24.f, 0.f, 4.f}, {26.f, 6.f, 34.f});
    level.box({40.f, 3.f, 40.f}, {52.f, 9.f, 52.f}, 1);
    env::OpennessMap map;
    env::OpennessSource source;
    source.vertices = level.vertices.data();
    source.triangles = level.triangles.data();
    source.count = u32(level.triangles.size());
    source.bounds.set({0.f, -1.f, 0.f}, {60.f, 9.f, 60.f});
    source.kinds = {Kind::solid, Kind::crown};
    map.Bake(source);
    env::OpennessFrame open;
    open.map = &map;

    CHECK_NEAR(open.OpenGround(28.f, 20.f, 8.f).y, 0.f, 0.2f, "beside the wall");
    CHECK_NEAR(open.OpenGround(46.f, 46.f, 8.f).y, 0.f, 0.2f, "under the tree");
    CHECK(_valid(open.OpenGround(-500.f, 20.f, 8.f)), "off the level");

    const Fvector low_west{-0.866f, 0.5f, 0.f}, low_east{0.866f, 0.5f, 0.f}, high_west{-0.1f, 0.995f, 0.f};
    CHECK(open.Sun({28.f, 0.f, 20.f}, low_west) == 0.f, "in the shade of the wall");
    CHECK(open.Sun({28.f, 0.f, 20.f}, low_east) == 1.f, "with the wall behind");
    CHECK(open.Sun({28.f, 0.f, 20.f}, high_west) == 1.f, "at noon");
    CHECK(open.Sun({28.f, 0.f, 20.f}, {0.f, 1.f, 0.f}) == 1.f, "with the sun overhead");
    CHECK(open.Sun({28.f, 0.f, 20.f}, {0.8f, -0.6f, 0.f}) == 0.f, "at night");
    const float leaves = open.Sun({36.f, 0.f, 46.f}, low_east);
    CHECK(leaves > 0.f && leaves < 1.f, "through leaves");
}

// What each source does to the air: out, in, round, down and along; a held one comes and goes with its owner; past the
// field's room the farthest are left out, and a cell of its index gives what all the rows asked one by one do.
TEST(env, wind_sources)
{
    using Shape = env::WindSource::Shape;
    const Fvector eye{0.f, 0.f, 0.f};
    env::WindField field;
    const auto show = [&](Shape shape, float y, float height, const Fvector& axis, float age)
    {
        env::WindSource source;
        source.shape = shape;
        source.pos.set(10.f, y, 10.f);
        source.axis = axis;
        source.radius = 8.f;
        source.height = height;
        source.hold = 1.f;
        env::WindSources sources;
        Device.fTimeGlobal = 50.f;
        sources.Submit(source);
        sources.Pack(50.f + age, eye, field);
    };
    const Fvector up{0.f, 1.f, 0.f}, east{1.f, 0.f, 0.f};

    show(Shape::blast, 1.f, 0.f, up, 0.2f);
    Fvector push = field.PushAt({14.4f, 1.f, 10.f});
    CHECK_NEAR(push.x, 2.f / 4.4f, 1e-3f, "at the front of a blast");
    CHECK_NEAR(push.z, 0.f, 1e-4f, "beside its way");
    CHECK(field.PushAt({17.9f, 1.f, 10.f}).magnitude() < 0.01f);
    CHECK(!field.Reaches({19.f, 1.f, 10.f}));
    show(Shape::blast, 1.f, 0.f, up, 0.35f);
    CHECK(field.PushAt({10.6f, 1.f, 10.f}).x < -0.1f);
    show(Shape::blast, 1.f, 0.f, up, 1.3f);
    CHECK(field.rows.empty());

    show(Shape::push, 1.f, 0.f, up, 0.5f);
    CHECK(field.PushAt({12.f, 1.f, 10.f}).x > 0.5f);
    show(Shape::pull, 1.f, 0.f, up, 0.5f);
    CHECK(field.PushAt({12.f, 1.f, 10.f}).x < -0.5f);
    CHECK(field.PushAt({10.f, 1.f, 8.f}).z > 0.5f);

    show(Shape::vortex, 1.f, 6.f, up, 0.5f);
    push = field.PushAt({12.4f, 1.f, 10.f});
    CHECK_NEAR(push.z, -1.f, 1e-3f, "round the axis");
    CHECK_NEAR(push.x, -0.25f, 1e-3f, "drawn in");
    CHECK(push.y > 0.1f);
    CHECK(field.PushAt({12.4f, 7.5f, 10.f}).magnitude() == 0.f);

    show(Shape::downwash, 12.f, 12.f, up, 0.5f);
    CHECK(field.PushAt({10.f, 6.f, 10.f}).y < -0.7f);
    CHECK(field.PushAt({18.f, 0.f, 10.f}).x > 0.4f);
    CHECK(field.PushAt({10.f, 0.f, 0.f}).z < -0.3f);
    CHECK(field.PushAt({35.f, 0.f, 10.f}).magnitude() == 0.f);

    show(Shape::jet, 1.f, 1.f, east, 0.5f);
    CHECK_NEAR(field.PushAt({14.f, 1.f, 10.f}).x, 0.5f, 1e-3f, "half the way of a jet");
    CHECK(field.PushAt({8.f, 1.f, 10.f}).magnitude() == 0.f);
    CHECK(field.PushAt({12.f, 1.f, 13.f}).magnitude() < 0.01f);

    env::WindSources held;
    env::WindSource rotor;
    rotor.shape = Shape::push;
    rotor.radius = 6.f;
    rotor.rise = rotor.fall = 0.5f;
    float level = 0.f;
    for (int i = 0; i < 40; ++i)
    {
        Device.fTimeGlobal = 60.f + 0.05f * float(i);
        if (i < 20)
        {
            rotor.pos.set(0.4f * float(i), 0.f, 0.f);
            held.Hold(7, rotor);
        }
        held.Pack(Device.fTimeGlobal, eye, field);
        const float now = field.rows.empty() ? 0.f : field.rows.front().amplitude;
        CHECK(field.rows.size() < 2);
        CHECK(i < 20 ? now >= level : now <= level);
        if (i == 19)
            CHECK_NEAR(now, 1.f, 1e-4f, "held");
        level = now;
    }
    CHECK(field.rows.empty());

    tests::Random random;
    env::WindSources many;
    Device.fTimeGlobal = 70.f;
    for (int i = 600; i--;)
    {
        env::WindSource source;
        source.shape = Shape(i % 6);
        source.pos.set(0.2f * float(i), random(-4.f, 4.f), 0.f);
        source.axis.set(random(-1.f, 1.f), random(-1.f, 1.f), random(-1.f, 1.f));
        source.radius = i % 50 ? random(1.f, 9.f) : 150.f;
        source.height = random(1.f, 9.f);
        source.strength = random(0.2f, 1.5f);
        source.hold = 5.f;
        many.Submit(source);
    }
    many.Pack(70.2f, eye, field);
    CHECK(field.rows.size() == env::WindField::max_rows);
    CHECK(field.rows.back().pos.x < 0.2f * 512.f);
    env::WindField single;
    for (int n = 0; n < 24; ++n)
    {
        const Fvector p{random(-20.f, 120.f), random(-6.f, 6.f), random(-20.f, 20.f)};
        Fvector sum{0.f, 0.f, 0.f};
        bool reached = false;
        for (const env::WindSourceRow& row : field.rows)
        {
            single.rows.assign(1, row);
            single.Index();
            sum.add(single.PushAt(p));
            reached |= single.Reaches(p);
        }
        CHECK(field.PushAt(p).distance_to(sum) < 1e-3f);
        CHECK(field.Reaches(p) == reached);
        CHECK(field.Reaches(p, 0.f) == reached);
        CHECK(!reached || field.Reaches(p, 3.f));
    }
}

// The air of a place: nothing of the weather's wind under a roof, and a local source on its own side of it alone.
TEST(env, air_under_a_roof)
{
    Blocks level;
    level.box({0.f, -1.f, 0.f}, {40.f, 0.f, 40.f});
    level.box({10.f, 3.f, 10.f}, {20.f, 3.2f, 20.f});
    env::OpennessMap map;
    env::OpennessSource source;
    source.vertices = level.vertices.data();
    source.triangles = level.triangles.data();
    source.count = u32(level.triangles.size());
    source.bounds.set({0.f, -1.f, 0.f}, {40.f, 4.f, 40.f});
    source.kinds = {env::OpennessSource::Kind::solid, env::OpennessSource::Kind::crown};
    map.Bake(source);

    auto now = std::make_unique<env::EnvironmentFrame>();
    now->openness.map = &map;
    now->wind.norm = 0.5f;
    const Fvector inside{12.f, 1.f, 15.f}, outside{8.f, 1.f, 15.f};
    CHECK(now->AirAt(inside).magnitude() == 0.f);
    CHECK(now->AirAt(outside).distance_to(now->wind.BreezeAt(outside).mul(now->WindExposure(outside))) < 1e-4f);

    env::WindField& field = now->wind.sources;
    const auto blow_from = [&](const Fvector& pos)
    {
        env::WindSource press;
        press.shape = env::WindSource::Shape::push;
        press.pos = pos;
        press.radius = 8.f;
        press.hold = 1.f;
        env::WindSources sources;
        Device.fTimeGlobal = 50.f;
        sources.Submit(press);
        sources.Pack(50.5f, {0.f, 0.f, 0.f}, field);
        field.skies.assign(1, now->openness.Sky(field.rows.front().pos));
    };
    blow_from({14.f, 1.f, 15.f});
    CHECK(now->StirAt(inside).x < -1.f);
    CHECK(now->StirAt(outside).magnitude() == 0.f);
    CHECK(now->wind.StirAt(outside).x < -0.5f);
    CHECK(now->AirAt(inside).distance_to(now->StirAt(inside)) < 1e-4f);
    blow_from({6.f, 1.f, 15.f});
    CHECK(now->StirAt(inside).magnitude() == 0.f);
    CHECK(now->StirAt(outside).x > 1.f);

    // A walker a hand's width off moves the air, and is not blown about by himself.
    now->wind.motors = 1;
    now->wind.motor_pos[0].i.x = inside.x - 0.1f;
    now->wind.motor_pos[0].i.y = inside.y;
    now->wind.motor_pos[0].i.z = inside.z;
    now->wind.motor_pos[0]._14_ = 0.55f;
    now->wind.motor_par[0].i.x = 1.15f;
    now->wind.motor_par[0].i.z = 0.3f;
    CHECK(now->AirAt(inside).x > 1.f);
    CHECK(now->WindAt(inside).magnitude() == 0.f);
}

// What the water of a level is made of: the two names of its line, of the line of all others when it has none, and the
// built-in material of a name nothing describes.
TEST(env, water_of_a_level)
{
    std::string text =
        "[water_levels]\n"
        "lake = mine, clear\n"
        "default = pond\n"
        "[water_impact]\n"
        "suppress_effects = hit_fx\\ring, hit_fx\\haze\n"
        "[water_profile_mine]\n"
        "sigma_t = 1, 2, -3\n"
        "scum = 0.5\n"
        "fetch_max = 9000\n";
    IReader reader(text.data(), text.size());
    const CInifile config(&reader);

    env::Water water;
    water.ReadProfiles(config, "lake");
    const env::WaterProfile& mine = water.State().profile[0];
    CHECK_NEAR(mine.sigma_t.x, 1.f, 1e-6f);
    CHECK_NEAR(mine.sigma_t.z, 0.f, 1e-6f);
    CHECK_NEAR(mine.scum, 0.5f, 1e-6f);
    CHECK_NEAR(mine.fetch_max, 500.f, 1e-6f);
    CHECK_NEAR(water.State().profile[1].sigma_t.x, 0.35f, 1e-6f);
    CHECK(da_particle_suppressed("hit_fx\\ring"));
    CHECK(da_particle_suppressed("hit_fx\\haze"));
    CHECK(!da_particle_suppressed("hit_fx\\spray"));

    // The level after it is of the others, and has one name.
    water.ReadProfiles(config, "yard");
    CHECK_NEAR(water.State().profile[0].sigma_t.x, 0.30f, 1e-6f);
    CHECK_NEAR(water.State().profile[1].sigma_t.x, 0.37f, 1e-6f);

    // Without the file there is nothing to leave out.
    std::string nothing = "\n";
    IReader empty(nothing.data(), nothing.size());
    water.ReadProfiles(CInifile(&empty), "lake");
    CHECK_NEAR(water.State().profile[0].sigma_t.x, 0.30f, 1e-6f);
    CHECK(!da_particle_suppressed("hit_fx\\ring"));
}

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
    ps_r__water_waves = 8;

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

        print(text, "%d wind %.4f %.4f %.4f %.4f %.4f %.4f %.4f | %.3f %.3f %.4f %.4f %.4f %.3f %.4f %.4f\n", i, air.dir,
            air.dir_aloft, air.norm, air.var, air.gust, air.gust_smooth, air.gust_event, air.field_ofs.x, air.field_ofs.y, air.tree_phase,
            air.puddle_run_rain, air.puddle_run_wind, air.time, air.aloft_ms, air.base);
        for (u32 row = 0; row < air.motors; ++row)
        {
            const float* p = air.motor_pos[row / 4][row % 4];
            const float* a = air.motor_par[row / 4][row % 4];
            print(text, " motor %.2f %.2f %.2f %.2f / %.4f %.4f %.4f %.4f\n", p[0], p[1], p[2], p[3], a[0], a[1], a[2], a[3]);
        }
        for (u32 row = 0; row < now.hits; ++row)
        {
            const float* p = now.hit_pos[row / 4][row % 4];
            const float* a = now.hit_par[row / 4][row % 4];
            print(text, " hit %.2f %.2f %.2f %.2f / %.4f %.4f %.1f %.4f\n", p[0], p[1], p[2], p[3], a[0], a[1], a[2], a[3]);
        }
        for (u32 row = 0; row < now.wakes; ++row)
        {
            const float* p = now.wake_pos[row / 4][row % 4];
            const float* a = now.wake_par[row / 4][row % 4];
            print(text, " wake %.2f %.2f %.2f %.2f / %.4f %.4f %.4f\n", p[0], p[1], p[2], p[3], a[0], a[1], a[2]);
        }
        print(text, " sea %.4f %.4f %.5f %.3f | %.2f %.1f %.0f | rain %.3f %.4f\n", now.sea.x, now.sea.y, now.sea.z,
            now.sea.w, now.body.x, now.body.y, now.body.w, rain_mmh, extinction);
        for (int r = 0; r < 8; r += 3)
        {
            const float* v = now.wave[r / 4][r % 4];
            print(text, " wave %.4f %.3f %.5f %.4f\n", v[0], v[1], v[2], v[3]);
        }
        for (int n = 0; n < 3; ++n)
        {
            const Fvector p{random(-40.f, 60.f), random(-3.f, 1.f), random(-40.f, 60.f)};
            const Fvector all = air.At(p, 1.5f), far_ones = air.BreezeAt(p, 4.f).add(air.StirAt(p));
            float surface = 0.f, bed = 0.f;
            const bool wet = now.map->At(p, surface, bed);
            // (The air of a blast is wind_sources' to check.)
            if (!air.sources.rows.empty())
                continue;
            print(text, " at %.4f %.4f | %.4f %.4f | %.4f %.4f | %d %.3f %.3f %.1f %d %.4f\n", all.x, all.z, far_ones.x, far_ones.z,
                air.ShakeAt(p), air.FieldAt(p.x, p.z), wet, surface, bed, now.map->ShoreDistance(p),
                now.map->FlowingAt(p), now.map->FillAt(p));
        }
    }
    tests::golden("env/wind_and_water.txt", text);
}

// What the local sources cost the processor: a frame of their upkeep and a question, by their number.
TEST(env_bench, local_sources)
{
    constexpr float side = 400.f;
    tests::Random random;
    Blocks level;
    level.box({0.f, -1.f, 0.f}, {side, 0.f, side});
    for (int i = 0; i < 300; ++i)
    {
        const Fvector at{random(0.f, side - 20.f), 0.f, random(0.f, side - 20.f)};
        level.box(at, {at.x + random(4.f, 20.f), random(3.f, 12.f), at.z + random(4.f, 20.f)});
    }
    env::OpennessMap map;
    env::OpennessSource source;
    source.vertices = level.vertices.data();
    source.triangles = level.triangles.data();
    source.count = u32(level.triangles.size());
    source.bounds.set({0.f, -1.f, 0.f}, {side, 13.f, side});
    source.kinds = {env::OpennessSource::Kind::solid, env::OpennessSource::Kind::crown};
    map.Bake(source);

    auto now = std::make_unique<env::EnvironmentFrame>();
    now->openness.map = &map;
    now->wind.norm = 0.5f;
    env::WindField& field = now->wind.sources;
    const Fvector eye{0.5f * side, 1.5f, 0.5f * side};
    for (const u32 count : {4u, 64u, 512u})
    {
        // The sources of a level: about the camera, half of them on the ground of the nearest hundred metres.
        xr_vector<env::WindSource> said(count);
        for (u32 i = 0; i < count; ++i)
        {
            env::WindSource& s = said[i];
            const float spread = i % 2 ? 50.f : 150.f;
            s.shape = env::WindSource::Shape(1 + i % 5);
            s.pos.set(eye.x + random(-spread, spread), random(0.f, 2.f), eye.z + random(-spread, spread));
            s.radius = random(2.f, 9.f);
            s.height = random(2.f, 8.f);
            s.rise = s.fall = 0.3f;
        }
        env::WindSources sources;
        constexpr u32 frames = 2000;
        double hold = 0., pack = 0.;
        for (u32 frame = 0; frame < frames; ++frame)
        {
            Device.fTimeGlobal = 100.f + 0.016f * float(frame);
            const tests::Stopwatch holding;
            for (u32 i = 0; i < count; ++i)
                sources.Hold(i + 1, said[i]);
            hold += holding.ms();
            const tests::Stopwatch packing;
            sources.Pack(Device.fTimeGlobal, {eye.x + 0.05f * float(frame % 100), eye.y, eye.z}, field);
            pack += packing.ms();
        }
        CHECK(field.rows.size() == count);
        const tests::Stopwatch covering;
        for (u32 frame = 0; frame < frames; ++frame)
        {
            field.skies.resize(field.rows.size());
            std::transform(field.rows.begin(), field.rows.end(), field.skies.begin(),
                [&](const env::WindSourceRow& row) { return now->openness.Sky(row.pos); });
        }
        const double sky = covering.ms();

        // What asks: a third at the sources, as their particles do, the rest anywhere.
        xr_vector<Fvector> places(30000);
        for (size_t i = 0; i < places.size(); ++i)
        {
            const Fvector& at = i % 3 ? eye : said[random.below(count)].pos;
            const float spread = i % 3 ? 100.f : 4.f;
            places[i].set(at.x + random(-spread, spread), random(0.f, 4.f), at.z + random(-spread, spread));
        }
        const auto ask = [&](const auto& question)
        {
            float sum = 0.f;
            const tests::Stopwatch watch;
            for (const Fvector& place : places)
                sum += question(place);
            CHECK(sum == sum);
            return watch.ms() * 1e6 / double(places.size());
        };
        const double push = ask([&](const Fvector& p) { return field.PushAt(p).x; });
        const double stir = ask([&](const Fvector& p) { return now->StirAt(p).x; });
        const double air = ask([&](const Fvector& p) { return now->AirAt(p).x; });
        const double reaches = ask([&](const Fvector& p) { return field.Reaches(p, 1.5f) ? 1.f : 0.f; });
        printf("        %3u sources: a frame said in %.1f us, packed in %.1f us, their skies %.1f us; a question: push %.0f ns,"
               " stir %.0f ns, air %.0f ns, whether an effect is reached %.0f ns\n",
            count, hold * 1000. / frames, pack * 1000. / frames, sky * 1000. / frames, push, stir, air, reaches);
    }
}

// A storm of discharges: each is whole and sound, its light is the authored curve's over its life, its channel goes from
// the cloud where it is seen to the ground, its thunder comes at the pace of sound - and the same dice give the same storm.
TEST(env, discharges)
{
    CLAItem curve;
    curve.Bake(15.f, 50, {{0, 0u}, {27, 0xffffffffu}, {31, 0u}, {42, 0xffffffffu}, {48, 0xffffffffu}, {49, 0u}});
    env::Storm storm;
    storm.eye.set(100.f, 12.f, -40.f);
    storm.far_plane = 450.f;
    storm.heading = 1.f;
    storm.altitude.set(deg2rad(20.f), deg2rad(60.f));
    storm.near_share = 0.94f;
    storm.far_share = 0.95f;
    storm.tilt = deg2rad(17.f);
    storm.duration = 0.35f;
    storm.cloud_base = 1500.f;
    storm.cloud_thickness = 600.f;
    const env::GroundRay flat = [](const Fvector& from, const Fvector& dir, float& range)
    {
        if (dir.y > -EPS_L)
            return false;
        range = from.y / -dir.y;
        return true;
    };

    RandomStream dice(7), again(7);
    u32 hidden = 0;
    for (u32 i = 0; i < 400; ++i)
    {
        const env::Discharge now = env::RollDischarge(dice, storm, curve, flat);
        const env::Discharge twin = env::RollDischarge(again, storm, curve, flat);
        CHECK(now.hidden == twin.hidden && now.life == twin.life && now.direction.similar(twin.direction) && now.ground.similar(twin.ground));
        CHECK(now.life > 0.f && now.stroke_count >= 2 && now.stroke_count <= env::Discharge::max_strokes);
        CHECK_NEAR(now.direction.magnitude(), 1.f, 1e-4f, "of discharge %u", i);
        Fvector to_top;
        to_top.sub(now.deck[0], storm.eye).normalize();
        CHECK_NEAR(to_top.dotproduct(now.direction), 1.f, 1e-4f, "the deck of discharge %u: %.6f", i, to_top.dotproduct(now.direction));

        CHECK(now.thunder_count == (now.hidden ? 1u : 3u));
        CHECK(now.thunder[0].delay == 0.f);
        for (u32 k = 1; k < now.thunder_count; ++k)
            CHECK(now.thunder[k].delay > now.thunder[k - 1].delay && now.thunder[k].volume < now.thunder[k - 1].volume);

        if (now.hidden)
        {
            ++hidden;
            for (float share = 0.f; share <= 1.f; share += 0.01f)
                CHECK(now.Light(share) >= 0.f && now.Light(share) <= 1.f);
            CHECK(now.branch_count == 0);
            continue;
        }

        float authored = 0.f, light = 0.f, peak = 0.f;
        for (u32 k = 0; k < 640; ++k)
        {
            const float share = (float(k) + 0.5f) / 640.f;
            const float color = float(color_get_G(curve.CalculateShare(share))) / 255.f;
            const float of_discharge = color * now.Light(share);
            CHECK(of_discharge >= 0.f);
            authored += color;
            light += of_discharge;
            peak = std::max(peak, of_discharge);
        }
        CHECK_NEAR(light / authored, 1.f, 0.1f, "the light of discharge %u", i);
        CHECK(peak < 2.2f, "of discharge %u: %g", i, peak);

        CHECK(now.grounded);
        CHECK_NEAR(now.ground.y, 0.f, 0.01f, "under discharge %u", i);
        CHECK(now.channel[0].pos.distance_to(now.deck[0]) < 1.f);
        CHECK(now.channel[env::Discharge::trunk_vertices - 1].pos.distance_to(now.ground) < 0.1f);
        for (u32 k = 1; k < env::Discharge::trunk_vertices; ++k)
            CHECK(_valid(now.channel[k].pos) && now.channel[k].way > now.channel[k - 1].way);
        CHECK(now.branch_count >= 2 && now.branch_count <= env::Discharge::max_branches);
        CHECK(now.Reach(0.f) < 0.01f || now.strokes[0].at == 0.f);
        CHECK_NEAR(now.Reach(1.f), 1.f, 1e-6f, "of discharge %u", i);
    }
    CHECK(hidden > 120 && hidden < 200);
}
