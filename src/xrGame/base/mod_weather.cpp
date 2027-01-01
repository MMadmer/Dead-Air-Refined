// Copyright (c) 2026 Grizzly
// Released under the MIT licence, see License.txt

#include "StdAfx.h"

#include "base/mod_weather.h"

#include "base/ModEvents.h"
#include "base/mod_values.h"
#include "xrCore/Tuning.h"
#include "xrEngine/Environment.h"
#include "xrEngine/IGame_Persistent.h"

#include <algorithm>
#include <format>

namespace ModWeather
{
namespace
{
// configs\engine\module_weather.ltx.
struct LayerRules
{
    float fade, fade_most;

    void Read(const Tuning::Section& in)
    {
        in(fade, "fade", 0.f);
        in(fade_most, "fade_most", 0.f);
    }
};
const Tuning::Table<LayerRules> g_layers{"engine_module_weather"};

const ModEvents::Event s_changed{"weather_changed"};
std::string s_last; // the weather the scripts know of
ModValues::Complaints s_complaints{"xms.weather"};

bool has_environment() { return g_pGamePersistent && g_pGamePersistent->pEnvironment; }

void put(lua_State* const L, const pcstr key, const float number)
{
    lua_pushnumber(L, number);
    lua_setfield(L, -2, key);
}

void put(lua_State* const L, const pcstr key, const shared_str& text)
{
    lua_pushstring(L, text.size() ? text.c_str() : "");
    lua_setfield(L, -2, key);
}

template <typename Color>
void put_color(lua_State* const L, const pcstr key, const Color& color)
{
    lua_createtable(L, 3, 0);
    for (const float number : {color.x, color.y, color.z})
    {
        lua_pushnumber(L, number);
        lua_rawseti(L, -2, int(lua_objlen(L, -2)) + 1);
    }
    lua_setfield(L, -2, key);
}

// () -> what the air is this frame | nil
int air(lua_State* const L)
{
    if (!has_environment())
        return 0;
    const env::Weather& weather = env::services().weather;
    const env::EnvironmentFrame& frame = env::frame();
    const env::WeatherFrame& now = frame.weather;

    lua_createtable(L, 0, 24);
    put(L, "name", weather.Name());
    put(L, "cycle", weather.CycleName());
    lua_pushboolean(L, weather.EffectPlays());
    lua_setfield(L, -2, "effect");
    put(L, "clock", now.clock);
    put(L, "rain", now.rain_density);
    put(L, "rain_asked", now.asked_rain);
    put(L, "snow", now.snow);
    put(L, "wetness", now.wetness);
    put(L, "temperature", frame.precipitation.air_temp);
    put(L, "clouds", now.clouds_color.w);
    put(L, "fog_density", now.fog_density);
    put(L, "fog_distance", now.fog_distance);
    put(L, "far_plane", now.far_plane);
    put(L, "sun_shafts", now.sun_shafts);
    put(L, "sun_height", rad2deg(now.sky_sun.height));
    put_color(L, "sun_dir", now.sun_dir);
    put_color(L, "sun_color", now.sun_color);
    put_color(L, "sky_color", now.sky_color);
    put_color(L, "fog_color", now.fog_color);
    put_color(L, "ambient", now.ambient);
    put_color(L, "hemi_color", now.hemi_color);
    put_color(L, "clouds_color", now.clouds_color);
    return 1;
}

// A number that may be left out, within its limits.
float read_option(lua_State* const L, const int at, const pcstr name, const float usual, const float most, const std::string_view owner)
{
    if (lua_isnoneornil(L, at))
        return usual;
    const auto number = ModValues::Number(L, at);
    if (!number)
        s_complaints.Tell(owner, std::format("the {} is no number, and is {}", name, usual));
    return std::clamp(number.value_or(usual), 0.f, most);
}

// (owner, { key = number | { a, b, c } }, weight, fade) -> whether the layer is there
int layer(lua_State* const L)
{
    const auto owner = ModValues::Text(L, 1);
    const auto refuse = [&](const std::string_view why) {
        s_complaints.Tell(owner.value_or("?"), why);
        lua_pushboolean(L, false);
        return 1;
    };
    if (!owner)
        return refuse("layer: the owner is the id of the module, a string");
    if (lua_type(L, 2) != LUA_TTABLE)
        return refuse("layer: what it changes is a table");
    if (!has_environment())
        return refuse("layer: there is no weather yet");
    const float weight = read_option(L, 3, "weight", 1.f, 1.f, *owner);
    const float fade = read_option(L, 4, "fade", g_layers->fade, g_layers->fade_most, *owner);
    const auto shares = ReadLayer(L, 2, weight, [&](const std::string_view what) { s_complaints.Tell(*owner, what); });
    if (!env::services().layers.Set(std::string(*owner).c_str(), shares, fade))
        return refuse(std::format("layer: there are {} layers over the weather, and no more at once", env::WeatherLayers::Most()));
    lua_pushboolean(L, true);
    return 1;
}

// (owner, fade)
int clear(lua_State* const L)
{
    if (const auto owner = ModValues::Text(L, 1); owner && has_environment())
        env::services().layers.Remove(std::string(*owner).c_str(), read_option(L, 2, "fade", g_layers->fade, g_layers->fade_most, *owner));
    return 0;
}

void bind(lua_State* const L)
{
    s_last.clear();
    s_complaints.Clear();
    if (has_environment())
        env::services().layers.Clear();
    lua_register(L, "xms_native_weather_air", &air);
    lua_register(L, "xms_native_weather_layer", &layer);
    lua_register(L, "xms_native_weather_clear", &clear);
}

constexpr pcstr lua = R"lua(
xms.weather_api = 1
local native = xms_native_weather_layer

local function axes(v) return { v.x, v.y, v.z } end

local function layer(owner, values, weight, fade)
    local plain = values
    if type(values) == "table" then
        plain = {}
        for key, value in pairs(values) do
            if type(value) == "userdata" then
                local ok, three = pcall(axes, value)
                value = ok and three or false
            end
            plain[key] = value
        end
    end
    return native(owner, plain, weight, fade)
end

xms.weather = { air = xms_native_weather_air, layer = layer, clear = xms_native_weather_clear }
)lua";
} // namespace

void Watch()
{
    const shared_str& now = env::services().weather.Name();
    if (!now.size() || s_last == now.c_str())
        return;
    const std::string from = std::exchange(s_last, now.c_str()), to = s_last;
    // The one the level starts with is no change.
    if (!from.empty() && s_changed.heard())
        s_changed.tell(from.c_str(), to.c_str());
}

env::WeatherLayers::Shares ReadLayer(lua_State* const L, const int at, const float weight, const std::function<void(std::string_view)>& wrong)
{
    env::WeatherLayers::Shares shares{};
    const auto rows = env::WeatherLayers::Keys();
    const int table = at > 0 ? at : lua_gettop(L) + at + 1;
    for (lua_pushnil(L); lua_next(L, table); lua_pop(L, 1))
    {
        const auto key = ModValues::Text(L, -2);
        const auto row = std::find_if(rows.begin(), rows.end(), [&](const auto& it) { return key && *key == it.name; });
        if (row == rows.end())
        {
            wrong(std::format("layer: there is no '{}' in the weather", key.value_or("?")));
            continue;
        }

        std::optional<Fvector> value;
        if (row->numbers == 3)
            value = ModValues::Three(L, lua_gettop(L));
        else if (const auto number = ModValues::Number(L, -1))
            value = Fvector{*number, 0.f, 0.f};
        if (!value)
        {
            wrong(std::format("layer: {} is {}", row->name, row->numbers == 3 ? "three finite numbers, { r, g, b }" : "one finite number"));
            continue;
        }

        auto& share = shares[size_t(row - rows.begin())];
        share.weight = weight;
        bool within = true;
        for (u32 i = 0; i < row->numbers; ++i)
        {
            const float number = (*value)[i];
            share.value[i] = std::clamp(number, row->least, row->most);
            within = within && share.value[i] == number;
        }
        if (!within)
            wrong(std::format("layer: {} is from {} to {}", row->name, row->least, row->most));
    }
    return shares;
}
} // namespace ModWeather

const ModApi::Part ModApi::weather{"weather", &ModWeather::bind, ModWeather::lua};
