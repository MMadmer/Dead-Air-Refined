// Copyright (c) 2026 Grizzly
// Released under the MIT licence, see License.txt
//
// What modules give to the places, the weather and the picture, as far as it needs no level: the force of an anomaly by its
// word, the layers over the weather, the numbers for shaders and the place of a model on a bone.
#include "xrGame/StdAfx.h"

#include "xrGame/base/mod_shaders.h"
#include "xrGame/base/mod_weather.h"
#include "xrGame/object/mod_visuals.h"
#include "xrGame/place/anomaly/Force.h"

#include "xrEngine/ShaderNumbers.h"
#include "xrEngine/env/Weather.h"
#include "xrEngine/env/WeatherLayers.h"

#include "check.h"

#include <lua.hpp>

#include <limits>
#include <string>
#include <utility>

namespace
{
// A state of Lua with one Part in it, or with none.
class State
{
public:
    explicit State(const ModApi::Part* part = nullptr)
    {
        luaL_openlibs(L);
        run("xms = {}");
        if (!part)
            return;
        part->bind(L);
        run(part->lua);
    }
    State(const State&) = delete;
    State& operator=(const State&) = delete;
    ~State() { lua_close(L); }

    void run(const pcstr text) const
    {
        if (luaL_dostring(L, text))
        {
            CHECK(false, "%s", lua_tostring(L, -1));
            lua_pop(L, 1);
        }
    }
    // Leaves the value on the stack, at its first place.
    void value(const pcstr text) const
    {
        lua_settop(L, 0);
        run((std::string("return ") + text).c_str());
    }
    bool truth(const pcstr text) const
    {
        value(text);
        return lua_toboolean(L, 1);
    }

    lua_State* const L{luaL_newstate()};
};

// The weather reads the game's settings: here there are none.
CEnvDescriptorMixer plain_weather()
{
    IReader nothing(const_cast<char*>(""), 0);
    CInifile settings(&nothing);
    const CInifile* const settings_before = std::exchange(pSettingsGrizzly, &settings);
    CEnvDescriptorMixer now;
    pSettingsGrizzly = settings_before;
    now.fog_color.set(0.2f, 0.4f, 0.6f);
    now.sun_color.set(0.5f, 0.5f, 0.5f);
    now.fog_density = 0.5f;
    now.fog_distance = 200.f;
    now.rain_density = now.own_rain = now.wetness = 0.2f;
    now.derive();
    return now;
}

using Layers = env::WeatherLayers;

Layers::Shares one_number(const Layers::Key key, const float value, const float weight = 1.f)
{
    Layers::Shares shares{};
    shares[key] = {{value, value, value, 0.f}, weight};
    return shares;
}

float fog_density(const Layers& layers)
{
    CEnvDescriptorMixer now = plain_weather();
    layers.Apply(now);
    return now.fog_density;
}
} // namespace

TEST(mod_world, a_force_is_named_by_its_word)
{
    using anomaly::Force;
    CHECK(anomaly::force_by_name("none") == Force::none);
    CHECK(anomaly::force_by_name("whirl") == Force::whirl);
    CHECK(anomaly::force_by_name("weightless") == Force::weightless);
    CHECK(!anomaly::force_by_name("Whirl") && !anomaly::force_by_name(""));
}

TEST(mod_world, no_layer_leaves_the_weather_to_the_bit)
{
    const CEnvDescriptorMixer before = plain_weather();
    CEnvDescriptorMixer now = plain_weather();
    Layers{}.Apply(now);
    CHECK(now.fog_density == before.fog_density && now.fog_near == before.fog_near && now.fog_far == before.fog_far);
    CHECK(now.fog_color.x == before.fog_color.x && now.env_color.x == before.env_color.x && now.own_rain == before.own_rain);
}

TEST(mod_world, a_layer_comes_changes_and_goes_over_its_seconds)
{
    Layers layers;
    CHECK(layers.Set("one", one_number(Layers::fog_density, 1.f), 2.f));
    CHECK_NEAR(fog_density(layers), 0.5f, 1e-6f);
    layers.Step(1.f);
    CHECK_NEAR(fog_density(layers), 0.75f, 1e-6f);
    layers.Step(5.f);
    CHECK_NEAR(fog_density(layers), 1.f, 1e-6f);

    // From what it is now, and by the weight alone where the number is new.
    CHECK(layers.Set("one", one_number(Layers::fog_density, 0.f), 1.f));
    layers.Step(0.5f);
    CHECK_NEAR(fog_density(layers), 0.5f, 1e-6f);
    layers.Step(0.5f);
    CHECK_NEAR(fog_density(layers), 0.f, 1e-6f);

    layers.Remove("one", 1.f);
    layers.Step(0.5f);
    CHECK_NEAR(fog_density(layers), 0.25f, 1e-6f);
    layers.Step(0.6f);
    CHECK(layers.size() == 0);
    CHECK_NEAR(fog_density(layers), 0.5f, 1e-6f);
}

TEST(mod_world, a_layer_at_once_and_one_over_another)
{
    Layers layers;
    layers.Set("one", one_number(Layers::fog_distance, 100.f), 0.f);
    layers.Set("two", one_number(Layers::fog_distance, 300.f, 0.5f), 0.f);
    CEnvDescriptorMixer now = plain_weather();
    layers.Apply(now);
    CHECK_NEAR(now.fog_distance, 200.f, 1e-3f);
    CHECK_NEAR(now.fog_far, 198.f, 1e-3f, "the fog's end follows its distance");

    layers.Remove("one", 0.f);
    layers.Step(0.f);
    CHECK(layers.size() == 1);
}

TEST(mod_world, a_tint_keeps_the_weathers_own)
{
    Layers layers;
    layers.Set("one", one_number(Layers::fog_tint, 0.5f), 0.f);
    CEnvDescriptorMixer now = plain_weather();
    layers.Apply(now);
    CHECK_NEAR(now.fog_color.x, 0.1f, 1e-6f);
    CHECK_NEAR(now.fog_color.z, 0.3f, 1e-6f);
    CHECK_NEAR(now.sun_color.x, 0.5f, 1e-6f);
}

TEST(mod_world, a_dry_layer_dries_the_storm_and_a_wet_one_adds_nothing_to_it)
{
    Layers layers;
    layers.Set("one", one_number(Layers::rain, 0.f), 0.f);
    CEnvDescriptorMixer now = plain_weather();
    now.front.rain[3] = 0.8f;
    layers.Apply(now);
    CHECK(now.own_rain == 0.f && now.rain_density == 0.f && now.wetness == 0.f && now.front.rain[3] == 0.f);

    layers.Set("one", one_number(Layers::rain, 1.f), 0.f);
    now = plain_weather();
    now.front.rain[3] = 0.3f;
    layers.Apply(now);
    CHECK_NEAR(now.own_rain, 1.f, 1e-6f);
    CHECK_NEAR(now.front.rain[3], 0.3f, 1e-6f);
}

TEST(mod_world, there_are_so_many_layers_and_no_more)
{
    Layers layers;
    for (size_t i = 0; i < Layers::Most(); ++i)
        CHECK(layers.Set(std::to_string(i).c_str(), one_number(Layers::clouds, 1.f), 0.f));
    CHECK(!layers.Set("more", one_number(Layers::clouds, 1.f), 0.f));
    CHECK(layers.Set("3", one_number(Layers::clouds, 0.f), 0.f), "who has one changes it");
    layers.Remove("5", 60.f);
    CHECK(layers.Set("more", one_number(Layers::clouds, 1.f), 0.f), "one that leaves gives its place up");
    CHECK(layers.size() == Layers::Most());
}

TEST(mod_world, a_layer_is_read_from_a_table)
{
    const State state;
    u32 wrong = 0;
    const auto read = [&](const pcstr text) {
        wrong = 0;
        state.value(text);
        return ModWeather::ReadLayer(state.L, 1, 0.5f, [&](std::string_view) { ++wrong; });
    };
    Layers::Shares shares = read("{ fog_color = { 0.1, 0.2, 0.3 }, rain = 1 }");
    CHECK(!wrong);
    CHECK_NEAR(shares[Layers::fog_color].value.y, 0.2f, 1e-6f);
    CHECK_NEAR(shares[Layers::fog_color].weight, 0.5f, 1e-6f);
    CHECK_NEAR(shares[Layers::rain].value.x, 1.f, 1e-6f);
    CHECK(shares[Layers::sun_color].weight == 0.f);

    // What is wrong is left out, what is too much is as much as may be.
    shares = read("{ fog_colour = 1, [3] = 1, rain = 'much', sun_color = { 1, 2 }, ambient = { 0/0, 0, 0 }, clouds = 7 }");
    CHECK(wrong == 6, "%u", wrong);
    CHECK_NEAR(shares[Layers::clouds].value.x, 1.f, 1e-6f);
    CHECK(shares[Layers::rain].weight == 0.f && shares[Layers::sun_color].weight == 0.f && shares[Layers::ambient].weight == 0.f);
    CHECK(lua_gettop(state.L) == 1);
}

TEST(mod_world, every_key_of_a_layer_has_its_row)
{
    const auto rows = Layers::Keys();
    CHECK(std::string(rows[Layers::fog_color].name) == "fog_color" && std::string(rows[Layers::fog_density].name) == "fog_density");
    CHECK(std::string(rows[Layers::sun_shafts].name) == "sun_shafts");
    for (const auto& row : rows)
        CHECK((row.numbers == 1 || row.numbers == 3) && row.least < row.most, "%s", row.name);
}

TEST(mod_world, without_a_weather_the_scripts_are_refused)
{
    const State state(&ModApi::weather);
    CHECK(state.truth("xms.weather_api == 1"));
    CHECK(state.truth("xms.weather.air() == nil"));
    CHECK(state.truth("xms.weather.layer('module', { rain = 1 }) == false"));
    CHECK(state.truth("xms.weather.layer(nil, 5) == false"));
}

TEST(mod_world, a_number_of_a_shader_has_one_owner)
{
    const State state(&ModApi::shaders);
    CHECK(state.truth("xms.shaders.set('one', 'heat', 0.5, 2)"));
    const auto slot = ShaderNumbers::Slot("heat");
    CHECK(slot && slot == ShaderNumbers::Slot("heat"));
    Fvector4 number = ShaderNumbers::Get(*slot);
    CHECK(number.x == 0.5f && number.y == 2.f && number.z == 0.f && number.w == 0.f);

    CHECK(!state.truth("xms.shaders.set('two', 'heat', 1)"));
    CHECK(!state.truth("xms.shaders.set('one', 'Heat', 1)"));
    CHECK(!state.truth("xms.shaders.set('one', 'heat', 0/0)"));
    CHECK(!state.truth("xms.shaders.set('one', 'heat', 'hot')"));
    CHECK(!state.truth("xms.shaders.set('one', 'heat')"));
    CHECK(ShaderNumbers::Get(*slot).x == 0.5f);
    CHECK(state.truth("xms.shaders.set('one', 'heat', -1e9)"));
    CHECK(ShaderNumbers::Get(*slot).x == -1e6f);

    state.run("xms.shaders.clear('one')");
    CHECK(ShaderNumbers::Get(*slot).x == 0.f);
    CHECK(state.truth("xms.shaders.set('two', 'heat', 1)"));
    CHECK(state.truth("(function() for i = 1, 31 do assert(xms.shaders.set('two', 'n' .. i, 1)) end return not xms.shaders.set('two', 'n32', 1) end)()"));

    // A new state of Lua begins with none.
    const State next(&ModApi::shaders);
    CHECK(ShaderNumbers::Get(*slot).x == 0.f);
}

TEST(mod_world, a_model_stands_where_the_table_says)
{
    const State state;
    u32 wrong = 0;
    const auto read = [&](const pcstr text) {
        wrong = 0;
        AttachedVisuals::Look look;
        state.value(text);
        ModVisuals::ReadPlace(state.L, 1, look, [&](std::string_view) { ++wrong; });
        CHECK(lua_gettop(state.L) == 1);
        return look;
    };
    AttachedVisuals::Look look = read("nil");
    CHECK(!wrong && look.shadow);
    CHECK_NEAR(look.offset.i.x, 1.f, 1e-6f);

    look = read("{ pos = { 0, 0.1, -0.2 }, rot = { 90, 0, 0 }, scale = 2, shadow = false }");
    CHECK(!wrong && !look.shadow);
    CHECK_NEAR(look.offset.c.y, 0.1f, 1e-6f);
    CHECK_NEAR(look.offset.c.z, -0.2f, 1e-6f);
    Fvector point;
    look.offset.transform_dir(point, Fvector{0.f, 1.f, 0.f});
    CHECK_NEAR(point.y, 2.f, 1e-5f);
    look.offset.transform_dir(point, Fvector{0.f, 0.f, 1.f});
    CHECK_NEAR(std::fabs(point.x), 2.f, 1e-5f);

    look = read("{ pos = { 0, 100, 0 }, rot = { 1 / 0, 0, 0 }, scale = 0 }");
    CHECK(wrong == 3, "%u", wrong);
    CHECK_NEAR(look.offset.c.y, 5.f, 1e-6f);
}

TEST(mod_world, a_model_lies_in_the_folder_of_the_models)
{
    CHECK(ModVisuals::ModelName("Dynamics/Equipments/Cap.OGF") == "dynamics\\equipments\\cap");
    CHECK(!ModVisuals::ModelName("..\\textures\\a") && !ModVisuals::ModelName("c:\\a") && !ModVisuals::ModelName("\\\\host\\a"));
    CHECK(!ModVisuals::ModelName("") && !ModVisuals::ModelName(".ogf"));
}
