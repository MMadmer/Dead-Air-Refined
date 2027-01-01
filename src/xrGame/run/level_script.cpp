////////////////////////////////////////////////////////////////////////////
//	Module 		: level_script.cpp
//	Created 	: 28.06.2004
//  Modified 	: 28.06.2004
//	Author		: Dmitriy Iassenev
//	Description : Level script export
////////////////////////////////////////////////////////////////////////////

#include "pch_script.h"
#include "object/Level.h"
#include "player/Actor.h"
#include "xrEngine/xr_level_controller.h"
#include "object/script_game_object.h"
#include "object/GameObject.h"
#include "xrAICore/Navigation/PatrolPath/patrol_path_storage.h"
#include "alife/xrServer.h"
#include "object/client_spawn_manager.h"
#include "xrEngine/IGame_Persistent.h"
#include "xrEngine/XR_IOConsole.h"
#include "xrEngine/da_season.h"
#include "xrEngine/da_climate.h"
#include "xrEngine/da_snow_field.h"
#include "object/game_cl_base.h"
#include "interface/GameUI.h"
#include "xrInterface/Stage/UIDialogWnd.h"
#include "base/date_time.h"
#include "base/ai_space.h"
#include "xrAICore/Navigation/level_graph.h"
#include "xrPhysics/PHCommander.h"
#include "xrPhysics/PHScriptCall.h"
#include "xrScriptEngine/script_engine.hpp"
#include "alife/game_sv_base.h"
#include "level/map_manager.h"
#include "alife/map_location.h"
#include "alife/alife_simulator.h"
#include "alife/alife_time_manager.h"
#include "xrInterface/Views/Lessons/UIGameTutorial.h"
#include "xrLocalization/Languages.h"
#include "alife/alife_object_registry.h"
#include "alife/xrServer_Objects_ALife_Monsters.h"
#include "interface/HUDManager.h"
#include "interface/ui/UIInventoryUtilities.h"
#include "level/raypick.h"
#include "item/player_hud.h"
#include "object/da_script_cam.h"
#include "item/da_gamepad_feedback.h"
#include "xrPhysics/console_vars.h"
#include "xrUICore/ui_defs.h"
#include "xrInterface/Views/Hud/UIMainIngameWnd.h"
#include "xrCDB/xr_collide_defs.h"
#include "base/actor_defs.h"
#include "level/Actor_Flags.h"
#include "level/da_ai.h"
#include "alife/alife_simulator_base.h"
#include "base/date_text.h"
#include "base/factions.h"
#include "xrInterface/Stage/UIDialogHolder.h"
#include "base/xr_time.h"
#include "xrCDB/xr_area.h"
#include "xrCore/Animation/PostProcess.hpp"
#include "xrCore/Tuning.h"
#include "xrEngine/CustomHUD.h"
#include "xrEngine/env/EnvironmentFrame.h"
#include "xrEngine/env/Timeline.h"
#include "xrEngine/env/Weather.h"
#include "xrEngine/env/WeatherFrame.h"
#include "xrEngine/env/WeatherKeys.h"
#include "xrEngine/env/Wind.h"
#include "xrEngine/env/WindSources.h"
#include "xrEngine/Environment.h"
#include "xrEngine/IGame_Level.h"
#include "xrEngine/xr_object_list.h"
#include "base/alife_space.h"
#include "base/character_info_defs.h"
#include "base/xrMessages.h"
#include "xrUICore/Windows/UIWindow.h"
#include "run/life_game.h"
#include "run/life_zone.h"

namespace
{
struct ScriptClock
{
    u32 longest;

    void Read(const Tuning::Section& in) { in(longest, "longest", 1, 36'500); }
};
const Tuning::Table<ScriptClock> g_script_clock{"engine_script_clock"};

struct ScriptWind
{
    float widest, rise_share, rise;

    void Read(const Tuning::Section& in)
    {
        in(widest, "widest");
        in(rise_share, "rise_share");
        in(rise, "rise");
    }
};
const Tuning::Table<ScriptWind> g_script_wind{"engine_script_wind"};

struct ScriptPhantom
{
    shared_str section;

    void Read(const Tuning::Section& in) { in(section, "section"); }
};
const Tuning::Table<ScriptPhantom> g_script_phantom{"engine_script_phantom"};

struct ScriptPostProcess
{
    float fades_by;

    void Read(const Tuning::Section& in) { in(fades_by, "fades_by"); }
};
const Tuning::Table<ScriptPostProcess> g_script_postprocess{"engine_script_postprocess"};
} // namespace

LPCSTR command_line() { return Core.Params; }
bool IsDynamicMusic() { return !!psActorFlags.test(AF_DYNAMIC_MUSIC); }
bool IsImportantSave() { return !!psActorFlags.test(AF_IMPORTANT_SAVE); }
void check_object(CScriptGameObject* object)
{
    try
    {
        Msg("check_object %s", object->Name());
    }
    catch (...)
    {
    }
}

CScriptGameObject* tpfGetActor()
{
    static bool first_time = true;
    if (first_time)
        GEnv.ScriptEngine->script_log(LuaMessageType::Error, "Do not use level.actor function!");
    first_time = false;

    CActor* l_tpActor = smart_cast<CActor*>(Level().CurrentEntity());
    if (l_tpActor)
        return (smart_cast<CGameObject*>(l_tpActor)->lua_game_object());
    else
        return (nullptr);
}

// Scripts find nobody who is told to go: the object may stand on the level for some frames yet, its entity is gone.
static CScriptGameObject* found_by_scripts(IGameObject* object)
{
    return object && !object->getDestroy() ? object->lua_game_object() : nullptr;
}

CScriptGameObject* get_object_by_name(LPCSTR caObjectName)
{
    static bool first_time = true;
    if (first_time)
        GEnv.ScriptEngine->script_log(LuaMessageType::Error, "Do not use level.object function!");
    first_time = false;

    return found_by_scripts(Level().Objects.FindObjectByName(caObjectName));
}

CScriptGameObject* get_object_by_id(u16 id) { return found_by_scripts(Level().Objects.net_Find(id)); }

// One that is told to go and has not gone yet remains, though no look-up gives it: its binder is still to say goodbye.
static bool object_remains(const u16 id) { return Level().Objects.net_Find(id); }

LPCSTR get_weather() { return env::services().weather.Name().c_str(); }
void set_weather(pcstr const weather_name, const bool forced)
{
    if (!Device.editor_mode())
        env::services().weather.SetCycle(weather_name, forced);
}

bool set_weather_fx(pcstr const weather_name)
{
    if (!Device.editor_mode())
        return env::services().weather.PlayEffect(weather_name);

    return false;
}

bool start_weather_fx_from_time(pcstr const weather_name, const float time)
{
    if (!Device.editor_mode())
        return env::services().weather.PlayEffectFrom(weather_name, time);

    return false;
}

bool is_wfx_playing() { return env::services().weather.EffectPlays(); }
float get_wfx_time() { return env::services().weather.EffectTimeLeft(); }
void stop_weather_fx() { env::services().weather.StopEffect(); }
// The timeline of the weather effect that plays (docs/dead-air/WEATHER.md, "Timelines") at a place of the level, or where the
// eye is.
pcstr timeline_phase_at(Fvector place)
{
    const env::Weather& weather = env::services().weather;
    const env::Timeline* storm = weather.Storm();
    const env::Timeline::Phase* phase = storm ? storm->At(weather.StormTime(place)) : nullptr;
    return phase ? phase->name.c_str() : "";
}
pcstr timeline_phase() { return timeline_phase_at(Device.vCameraPosition); }
// The seconds until a phase begins there, negative since it has; math.huge while nothing that has the phase plays.
float timeline_time_to_at(pcstr phase, Fvector place)
{
    const env::Weather& weather = env::services().weather;
    const env::Timeline* storm = weather.Storm();
    const env::Timeline::Phase* wanted = storm ? storm->Find(phase) : nullptr;
    return wanted ? (wanted->begin - weather.StormTime(place)) / std::max(weather.Factor(), EPS_L) : std::numeric_limits<float>::infinity();
}
float timeline_time_to(pcstr phase) { return timeline_time_to_at(phase, Device.vCameraPosition); }
float timeline_value_at(pcstr track, Fvector place)
{
    const env::Weather& weather = env::services().weather;
    const env::Timeline* storm = weather.Storm();
    return storm ? storm->Value(track, weather.StormTime(place)) : 0.f;
}
float timeline_value(pcstr track) { return timeline_value_at(track, Device.vCameraPosition); }
void set_time_factor(const float time_factor)
{
    if (Device.editor_mode())
        return;

    Level().Server->GetGameState()->SetGameTimeFactor(time_factor);
}

float get_time_factor() { return (Level().GetGameTimeFactor()); }

CALifeTimeManager& game_clock() { return Level().Server->GetGameState()->alife().time_manager(); }

// A factor held over the usual one for as long as a thing of the holder lasts (a surge, a storm). The last one held runs,
// set_time_factor changes the one that runs, and the usual one is back when the last hold is let go.
void hold_time_factor(pcstr who, float time_factor)
{
    if (!Device.editor_mode() && ai().get_alife())
        game_clock().hold_time_factor(who, time_factor);
}
void release_time_factor(pcstr who)
{
    if (ai().get_alife())
        game_clock().release_time_factor(who);
}
float usual_time_factor() { return ai().get_alife() ? game_clock().usual_time_factor() : get_time_factor(); }
void set_game_difficulty(ESingleGameDifficulty dif)
{
    g_SingleGameDifficulty = dif;
    Level().game->OnDifficultyChanged();
}
ESingleGameDifficulty get_game_difficulty() { return g_SingleGameDifficulty; }
u32 get_time_days()
{
    u32 year = 0, month = 0, day = 0, hours = 0, mins = 0, secs = 0, milisecs = 0;
    const auto gameTime =
        (g_pGameLevel && Level().game) ? Level().GetGameTime() :
        ai().get_alife()              ? ai().alife().time_manager().game_time() : ALife::_TIME_ID{};
    split_time(gameTime, year, month, day, hours, mins, secs, milisecs);
    return day;
}

u32 get_time_hours()
{
    u32 year = 0, month = 0, day = 0, hours = 0, mins = 0, secs = 0, milisecs = 0;
    const auto gameTime =
        (g_pGameLevel && Level().game) ? Level().GetGameTime() :
        ai().get_alife()              ? ai().alife().time_manager().game_time() : ALife::_TIME_ID{};
    split_time(gameTime, year, month, day, hours, mins, secs, milisecs);
    return hours;
}

u32 get_time_minutes()
{
    u32 year = 0, month = 0, day = 0, hours = 0, mins = 0, secs = 0, milisecs = 0;
    const auto gameTime =
        (g_pGameLevel && Level().game) ? Level().GetGameTime() :
        ai().get_alife()              ? ai().alife().time_manager().game_time() : ALife::_TIME_ID{};
    split_time(gameTime, year, month, day, hours, mins, secs, milisecs);
    return mins;
}

// The one entrance for whoever leaps over time (docs/dead-air/LIFE.md, 2). Scripts have divided by
// zero on the way here; the parts count as whole numbers, and the clock never goes back.
void change_game_time(double days, double hours, double mins)
{
    if (!ai().get_alife())
        return;

    const double longest = double(g_script_clock->longest) * 86400.;
    const auto whole_part = [](const double value) { return std::isfinite(value) ? std::trunc(value) : 0.; };
    const double asked = whole_part(days) * 86400. + whole_part(hours) * 3600. + whole_part(mins) * 60.;
    const double seconds = std::clamp(asked, 0., longest);
    if (seconds != asked || !std::isfinite(days + hours + mins))
        Msg("! level.change_game_time(%g, %g, %g): the clock is moved by %.0f seconds", days, hours, mins, seconds);
    if (seconds <= 0.)
        return;

    const u64 milliseconds = u64(seconds) * 1000;
    LifeZone::Leaps(milliseconds);
    env::services().weather.Skip(float(seconds));
    CALifeTimeManager& clock = game_clock();
    clock.set_game_time(clock.game_time() + milliseconds);
    LifeGame::Leaped(milliseconds);
}

float high_cover_in_direction(u32 level_vertex_id, const Fvector& direction)
{
    float y, p;
    direction.getHP(y, p);
    return (ai().level_graph().high_cover_in_direction(y, level_vertex_id));
}

float low_cover_in_direction(u32 level_vertex_id, const Fvector& direction)
{
    float y, p;
    direction.getHP(y, p);
    return (ai().level_graph().low_cover_in_direction(y, level_vertex_id));
}

float rain_factor() { return env::frame().weather.rain_density; }
// How open the player's place is, 0..1, in any weather: nothing of the rain is in it, whatever its name.
float get_rain_volume() { return env::services().GetRainVolume(); }
// The rain arriving at the head: density times sky cover. What the rain physically wets wants this one.
float get_rain_exposure() { return env::services().GetRainExposure(); }
// The rain at a place under the open sky, 0..1: there what rain_factor is where the player stands. A roof is not asked for.
float rain_at(const Fvector& place) { return env::frame().rain.At(place); }
// How wet the ground is at a place, 0..1: what lies on it or what it has taken up. None under a roof.
float wetness_at(const Fvector& place)
{
    const env::EnvironmentFrame& now = env::frame();
    const env::GroundWet wet = now.wet.At(place);
    return std::max(wet.film, wet.soak) * now.openness.Sky(place);
}
float get_season_k() { return env::services().season; }
void set_season_k(float value) { env::services().SetSeason(value); }
// The time of year the world shows (r__season, docs/dead-air/SEASONS.md): the day of a 365-day year,
// 0 = 1 January 00:00, continuous; and the choice, 0 = the computer's calendar, 1..12 = a month, 13 = the game's.
float season_day() { return da_season_day(); }
u32 season_choice() { return da_season_choice(); }
// The climate (docs/dead-air/WEATHER.md): whether it drives the weather (r__season_weather), the sky it wants now
// (an AtmosFear state name), the cycle the weather manager set for that sky, "" when the sky is not the climate's, and
// the game's seed of it.
bool climate_enabled() { return da_climate_enabled(); }
pcstr climate_sky() { return da_sky_name(da_climate_now().sky); }
pcstr climate_cycle() { return xr_text(env::services().weather.ClimateCycle()); }
void climate_set_cycle(pcstr cycle) { env::services().weather.SetClimateCycle(cycle); }
// (Whether it drives the sky is seen by the cycle itself. Scripts that say it still may.)
void climate_set_sky_driven(bool) {}
u32 climate_seed() { return da_climate_seed(); }
void climate_set_seed(u32 seed) { da_climate_set_seed(seed); }
pcstr climate_state_save() { return da_climate_state_save(); }
bool climate_state_load(pcstr text) { return da_climate_state_load(text); }
// The air temperature here and now (C), the open snowpack (m) and the ice of standing water (m); the wind is
// level.environment():wind_speed().
float air_temperature() { return env::frame().precipitation.air_temp; }
// The hour of the sky (0..24): the level's clock on the day the weather cycles were drawn for (sunrise 6:15, sunset
// 19:55), so a winter's 17:00 is already its dusk; what "day" and "night" mean to anything that looks at the light.
float sky_hours() { return env::frame().weather.clock / 3600.f; }
float snow_depth() { return da_climate_outdoors() ? da_climate_state().depth : 0.f; }
float ice_thickness() { return da_climate_outdoors() ? da_climate_state().ice[0] : 0.f; }
float snow_factor() { return env::frame().weather.snow; }
u32 vertex_in_direction(u32 level_vertex_id, Fvector direction, float max_distance)
{
    direction.normalize_safe();
    direction.mul(max_distance);
    Fvector start_position = ai().level_graph().vertex_position(level_vertex_id);
    Fvector finish_position = Fvector(start_position).add(direction);
    u32 result = u32(-1);
    ai().level_graph().farthest_vertex_in_direction(level_vertex_id, start_position, finish_position, result, nullptr);
    return (ai().level_graph().valid_vertex_id(result) ? result : level_vertex_id);
}

Fvector vertex_position(u32 level_vertex_id)
{
    return ai().level_graph().vertex_position(level_vertex_id);
}
bool valid_vertex_id(u32 level_vertex_id) { return ai().level_graph().valid_vertex_id(level_vertex_id); }
void map_add_object_spot(u16 id, LPCSTR spot_type, LPCSTR text)
{
    CMapManager& maps = Level().MapManager();
    CMapLocation* ml = maps.Find(maps.AddMapLocation(spot_type, id));
    if (ml && xr_strlen(text))
        ml->SetHint(text);
}

void map_add_object_spot_ser(u16 id, LPCSTR spot_type, LPCSTR text)
{
    CMapManager& maps = Level().MapManager();
    CMapLocation* ml = maps.Find(maps.AddMapLocation(spot_type, id));
    if (!ml)
        return;
    if (xr_strlen(text))
        ml->SetHint(text);
    ml->SetSerializable(true);
}

void map_change_spot_hint(u16 id, LPCSTR spot_type, LPCSTR text)
{
    CMapLocation* ml = Level().MapManager().GetMapLocation(spot_type, id);
    if (!ml)
        return;
    ml->SetHint(text);
}

void map_remove_object_spot(u16 id, LPCSTR spot_type) { Level().MapManager().RemoveMapLocation(spot_type, id); }
u16 map_has_object_spot(u16 id, LPCSTR spot_type) { return Level().MapManager().HasMapLocation(spot_type, id); }
bool map_has_free_object_spot(u16 id, LPCSTR spot_type) { return Level().MapManager().GetFreeMapLocation(spot_type, id); }
bool patrol_path_exists(LPCSTR patrol_path) { return (!!ai().patrol_paths().path(patrol_path, true)); }
void prefetch_sound(LPCSTR name) { Level().PrefetchSound(name); }
CClientSpawnManager& get_client_spawn_manager() { return (Level().client_spawn_manager()); }

void start_stop_menu(CUIDialogWnd* pDialog, bool bDoHideIndicators)
{
    if (pDialog->IsShown())
        pDialog->HideDialog();
    else
        pDialog->ShowDialog(bDoHideIndicators);
}

void add_dialog_to_render(CUIDialogWnd* pDialog) { CurrentGameUI()->AddDialogToRender(pDialog); }
void remove_dialog_to_render(CUIDialogWnd* pDialog) { CurrentGameUI()->RemoveDialogToRender(pDialog); }

CUIDialogWnd* main_input_receiver()
{
    return HUD().GetGameUI()->TopInputReceiver();
}

void hide_indicators()
{
    if (CurrentGameUI())
    {
        CurrentGameUI()->HideShownDialogs();
        CurrentGameUI()->ShowGameIndicators(false);
        CurrentGameUI()->ShowCrosshair(false);
    }
    psActorFlags.set(AF_GODMODE_RT, TRUE);
}

void hide_indicators_safe()
{
    if (CurrentGameUI())
    {
        CurrentGameUI()->ShowGameIndicators(false);
        CurrentGameUI()->ShowCrosshair(false);
    }
    psActorFlags.set(AF_GODMODE_RT, TRUE);
}

void show_indicators()
{
    if (CurrentGameUI())
    {
        CurrentGameUI()->ShowGameIndicators(true);
        CurrentGameUI()->ShowCrosshair(true);
        // Under the windows that are open as well.
        CurrentGameUI()->LetIndicators();
    }
    psActorFlags.set(AF_GODMODE_RT, FALSE);
}

void show_weapon(bool b)
{
    if (psActorFlags.test(AF_GODMODE) && Actor())
        return;

    psHUD_Flags.set(HUD_WEAPON_RT2, b);
}
bool is_level_present() { return (!!g_pGameLevel); }
void add_call(const luabind::functor<bool>& condition, const luabind::functor<void>& action)
{
    luabind::functor<bool> _condition = condition;
    luabind::functor<void> _action = action;
    CPHScriptCondition* c = xr_new<CPHScriptCondition>(_condition);
    CPHScriptAction* a = xr_new<CPHScriptAction>(_action);
    Level().ph_commander_scripts().add_call(c, a);
}

void remove_call(const luabind::functor<bool>& condition, const luabind::functor<void>& action)
{
    CPHScriptCondition c(condition);
    CPHScriptAction a(action);
    Level().ph_commander_scripts().remove_call(&c, &a);
}

void add_call(const luabind::object& lua_object, LPCSTR condition, LPCSTR action)
{
    luabind::functor<bool> _condition = luabind::object_cast<luabind::functor<bool>>(lua_object[condition]);
    luabind::functor<void> _action = luabind::object_cast<luabind::functor<void>>(lua_object[action]);
    CPHScriptObjectConditionN* c = xr_new<CPHScriptObjectConditionN>(lua_object, _condition);
    CPHScriptObjectActionN* a = xr_new<CPHScriptObjectActionN>(lua_object, _action);
    Level().ph_commander_scripts().add_call_unique(c, c, a, a);
}

void remove_call(const luabind::object& lua_object, LPCSTR condition, LPCSTR action)
{
    CPHScriptObjectCondition c(lua_object, condition);
    CPHScriptObjectAction a(lua_object, action);
    Level().ph_commander_scripts().remove_call(&c, &a);
}

void add_call(
    const luabind::object& lua_object, const luabind::functor<bool>& condition, const luabind::functor<void>& action)
{
    CPHScriptObjectConditionN* c = xr_new<CPHScriptObjectConditionN>(lua_object, condition);
    CPHScriptObjectActionN* a = xr_new<CPHScriptObjectActionN>(lua_object, action);
    Level().ph_commander_scripts().add_call(c, a);
}

void remove_call(
    const luabind::object& lua_object, const luabind::functor<bool>& condition, const luabind::functor<void>& action)
{
    CPHScriptObjectConditionN c(lua_object, condition);
    CPHScriptObjectActionN a(lua_object, action);
    Level().ph_commander_scripts().remove_call(&c, &a);
}

void remove_calls_for_object(const luabind::object& lua_object)
{
    CPHSriptReqObjComparer c(lua_object);
    Level().ph_commander_scripts().remove_calls(&c);
}

CEnvironment* environment() { return &env::services(); }
CEnvDescriptor* current_environment(CEnvironment* self) { return &self->weather.now; }

// ---- The wind service, for scripts. ---------------------------------------------------------
// Everything a mod might want to ask or do: the mean speed and heading, the local wind at a
// point (gust field, eddies, height profile, blast rings), how exposed a point is, and two
// ways to push on it - a blast ring (an explosion the engine did not see) and a freeze for
// screenshots. Speeds are m/s, headings radians (0 = +Z, clockwise from above).
float env_wind_speed(CEnvironment*) { return env::frame().wind.SpeedMs(); }
float env_wind_direction(CEnvironment*) { return env::frame().wind.dir; }

// Input actions from script: press, hold (every frame, the way a held key arrives) and release
// an action of xr_level_controller.h by id, or look an id up by its binding name. The QA probes
// walk the actor through water with these; a mod can drive the player the same way.
static CActor* script_input_actor() { return smart_cast<CActor*>(Level().CurrentEntity()); }
void level_press_action(int action)
{
    if (CActor* a = script_input_actor())
        a->IR_OnKeyboardPress(action);
}
void level_hold_action(int action)
{
    if (CActor* a = script_input_actor())
        a->IR_OnKeyboardHold(action);
}
void level_release_action(int action)
{
    if (CActor* a = script_input_actor())
        a->IR_OnKeyboardRelease(action);
}
int level_action_id(pcstr name) { return int(ActionNameToId(name, true)); }
float env_wind_gust(CEnvironment*) { return env::frame().wind.gust; }
Fvector env_wind_at(CEnvironment*, const Fvector& pos) { return env::frame().wind.At(pos); }
Fvector env_wind_at_height(CEnvironment*, const Fvector& pos, float height)
{
    return env::frame().wind.At(pos, height);
}
float env_wind_exposure(CEnvironment*, const Fvector& pos) { return env::frame().WindExposure(pos); }
void env_wind_blast(CEnvironment* self, const Fvector& pos, float radius, float strength)
{
    self->wind.Impulse(pos, radius, strength);
}
void env_wind_press(CEnvironment* self, const Fvector& pos, float radius, float strength)
{
    self->wind.Press(pos, radius, strength);
}
static bool wind_shape(pcstr name, env::WindSource::Shape& shape)
{
    static constexpr std::pair<pcstr, env::WindSource::Shape> shapes[] = {{"blast", env::WindSource::Shape::blast},
        {"push", env::WindSource::Shape::push}, {"pull", env::WindSource::Shape::pull},
        {"vortex", env::WindSource::Shape::vortex}, {"downwash", env::WindSource::Shape::downwash},
        {"jet", env::WindSource::Shape::jet}};
    for (const auto& [word, value] : shapes)
        if (!xr_strcmp(word, name))
        {
            shape = value;
            return true;
        }
    Msg("! [wind] no source of the shape '%s'", name);
    return false;
}
void env_wind_source(CEnvironment* self, pcstr shape, const Fvector& pos, const Fvector& axis, float radius, float height,
    float strength, float seconds)
{
    env::WindSource source;
    if (!wind_shape(shape, source.shape))
        return;
    source.pos = pos;
    source.axis = axis;
    source.radius = std::min(radius, g_script_wind->widest);
    source.height = height;
    source.strength = strength;
    source.rise = source.fall = std::min(g_script_wind->rise_share * seconds, g_script_wind->rise);
    source.hold = seconds - source.rise - source.fall;
    self->wind.Submit(source);
}
void env_wind_hold(CEnvironment* self, u32 owner, pcstr shape, const Fvector& pos, const Fvector& axis, float radius,
    float height, float strength)
{
    env::WindSource source;
    if (!wind_shape(shape, source.shape))
        return;
    source.pos = pos;
    source.axis = axis;
    source.radius = std::min(radius, g_script_wind->widest);
    source.height = height;
    source.strength = strength;
    source.rise = source.fall = g_script_wind->rise;
    // (The engine's own owners are the objects' ids and end below 65537.)
    self->wind.Hold(owner + 0x20000u, source);
}
void env_wind_freeze(CEnvironment*, bool freeze) { env::wind_settings.frozen = freeze; }
extern bool g_bDisableAllInput;
extern bool g_bDisableAllActions;
void disable_input()
{
    if (psActorFlags.test(AF_GODMODE) && Actor())
        return;

    g_bDisableAllInput = true;
    da_ai_scene(true);
}
void disable_actions()
{
    g_bDisableAllActions = true;
}
void enable_input()
{
    g_bDisableAllInput = false;
    g_bDisableAllActions = false;
    da_ai_scene(false);
}

void spawn_phantom(const Fvector& position)
{
    Level().spawn_item(g_script_phantom->section.c_str(), position, u32(-1), u16(-1), false);
}
Fbox get_bounding_volume() { return Level().ObjectSpace.GetBoundingVolume(); }
void iterate_sounds(LPCSTR prefix, u32 max_count, const CScriptCallbackEx<void>& callback)
{
    for (int j = 0, N = _GetItemCount(prefix); j < N; ++j)
    {
        string_path s;
        pstr S = (pstr)&s;
        _GetItem(prefix, j, s);
        for (const xr_string& name : GEnv.Sound->series(S, max_count))
            callback(name.c_str());
    }
}

void iterate_sounds1(LPCSTR prefix, u32 max_count, luabind::functor<void> functor)
{
    CScriptCallbackEx<void> temp;
    temp.set(functor);
    iterate_sounds(prefix, max_count, temp);
}

void iterate_sounds2(LPCSTR prefix, u32 max_count, luabind::object object, luabind::functor<void> functor)
{
    CScriptCallbackEx<void> temp;
    temp.set(functor, object);
    iterate_sounds(prefix, max_count, temp);
}

#include "item/ActorEffector.h"
float add_cam_effector(LPCSTR fn, int id, bool cyclic, LPCSTR cb_func)
{
    CAnimatorCamEffectorScriptCB* e = xr_new<CAnimatorCamEffectorScriptCB>(cb_func);
    e->SetType((ECamEffectorType)id);
    e->SetCyclic(cyclic);
    e->Start(fn);
    Actor()->Cameras().AddCamEffector(e);
    return e->GetAnimatorLength();
}

float add_cam_effector2(LPCSTR fn, int id, bool cyclic, LPCSTR cb_func, float cam_fov)
{
    CAnimatorCamEffectorScriptCB* e = xr_new<CAnimatorCamEffectorScriptCB>(cb_func);
    e->m_bAbsolutePositioning = true;
    e->m_fov = cam_fov;
    e->SetType((ECamEffectorType)id);
    e->SetCyclic(cyclic);
    e->Start(fn);
    Actor()->Cameras().AddCamEffector(e);
    return e->GetAnimatorLength();
}

float add_cam_effector3(LPCSTR fn, int id, bool cyclic, LPCSTR cb_func)
{
    CAnimatorCamEffectorScriptCB* e = xr_new<CAnimatorCamEffectorScriptCB>(cb_func);
    e->SetType((ECamEffectorType)id);
    e->SetCyclic(cyclic);
    e->Start(fn);
    e->SetHudAffect(false);
    Actor()->Cameras().AddCamEffector(e);
    return e->GetAnimatorLength();
}

void set_ambient_volume(float volume) { Level().SetAmbientVolume(volume); }

void remove_cam_effector(int id) { Actor()->Cameras().RemoveCamEffector((ECamEffectorType)id); }
float get_snd_volume() { return psSoundVFactor; }
void set_snd_volume(float v)
{
    psSoundVFactor = v;
    clamp(psSoundVFactor, 0.0f, 1.0f);
}
// Within the range of the setting hud_fov; 0 gives the hands back to it.
void set_scene_hud_fov(float fov)
{
    float least = 0.f, most = 0.f;
    Console->GetFloat("hud_fov", least, most);
    g_scene_hud_fov = fov > 0.f ? clampr(fov, least, most) : 0.f;
}
// A script may give nil for a name.
bool has_sound_state(pcstr state) { return state && GEnv.Sound->has_state(state); }
float get_sound_state(pcstr state) { return state ? GEnv.Sound->state(state) : 0.f; }
void set_sound_state_of(pcstr state, float share, pcstr owner)
{
    if (state && std::isfinite(share))
        GEnv.Sound->set_state(state, owner ? owner : "scripts", share);
}
void set_sound_state(pcstr state, float share) { set_sound_state_of(state, share, nullptr); }

#include "player/actor_statistic_mgr.h"
void add_actor_points(LPCSTR sect, LPCSTR detail_key, int cnt, int pts)
{
    return Actor()->StatisticMgr().AddPoints(sect, detail_key, cnt, pts);
}

void add_actor_points_str(LPCSTR sect, LPCSTR detail_key, LPCSTR str_value)
{
    return Actor()->StatisticMgr().AddPoints(sect, detail_key, str_value);
}

int get_actor_points(LPCSTR sect) { return Actor()->StatisticMgr().GetSectionPoints(sect); }
void add_complex_effector(LPCSTR section, int id) { AddEffector(Actor()->Cameras(), id, section); }
void remove_complex_effector(int id) { RemoveEffector(Actor()->Cameras(), id); }
#include "player/PostprocessAnimator.h"
void add_pp_effector(LPCSTR fn, int id, bool cyclic)
{
    CPostprocessAnimator* pp = xr_new<CPostprocessAnimator>(id, cyclic);
    pp->Load(fn);
    Actor()->Cameras().AddPPEffector(pp);
}

void remove_pp_effector(int id)
{
    CPostprocessAnimator* pp = smart_cast<CPostprocessAnimator*>(Actor()->Cameras().GetPPEffector((EEffectorPPType)id));

    if (pp)
        pp->Stop(g_script_postprocess->fades_by);
}

void set_pp_effector_factor(int id, float f, float f_sp)
{
    CPostprocessAnimator* pp = smart_cast<CPostprocessAnimator*>(Actor()->Cameras().GetPPEffector((EEffectorPPType)id));

    if (pp)
        pp->SetDesiredFactor(f, f_sp);
}

void set_pp_effector_factor2(int id, float f)
{
    CPostprocessAnimator* pp = smart_cast<CPostprocessAnimator*>(Actor()->Cameras().GetPPEffector((EEffectorPPType)id));

    if (pp)
        pp->SetCurrentFactor(f);
}

#include "object/relation_registry.h"

namespace
{
// A community a script names. One the game has not - a name a script made from somebody else's
// data, or no name at all - is said once and taken for none: the question is answered as neutral
// and the change is not made. Asked the old way it stopped the game, in the middle of whatever
// the script was reacting to.
bool script_community(LPCSTR name, CHARACTER_COMMUNITY& out, pcstr asking)
{
    out.set(name ? name : "", true);
    if (out.index() != NO_COMMUNITY_INDEX)
        return true;
    static xr_vector<xr_string> said;
    const xr_string key = name ? name : "";
    if (said.size() < 32 && std::find(said.begin(), said.end(), key) == said.end())
    {
        said.push_back(key);
        Msg("! [script] relation_registry.%s: the game has no community '%.64s' - taken for none", asking,
            key.c_str());
    }
    return false;
}
} // namespace

int g_community_goodwill(LPCSTR _community, int _entity_id)
{
    CHARACTER_COMMUNITY c;
    if (!script_community(_community, c, "community_goodwill"))
        return 0;

    return RELATION_REGISTRY().GetCommunityGoodwill(c.index(), u16(_entity_id));
}

void g_set_community_goodwill(LPCSTR _community, int _entity_id, int val)
{
    CHARACTER_COMMUNITY c;
    if (!script_community(_community, c, "set_community_goodwill"))
        return;
    RELATION_REGISTRY().SetCommunityGoodwill(c.index(), u16(_entity_id), val);
}

void g_change_community_goodwill(LPCSTR _community, int _entity_id, int val)
{
    CHARACTER_COMMUNITY c;
    if (!script_community(_community, c, "change_community_goodwill"))
        return;
    RELATION_REGISTRY().ChangeCommunityGoodwill(c.index(), u16(_entity_id), val);
}

int g_get_community_relation(LPCSTR comm_from, LPCSTR comm_to)
{
    CHARACTER_COMMUNITY community_from;
    CHARACTER_COMMUNITY community_to;
    if (!script_community(comm_from, community_from, "community_relation") ||
        !script_community(comm_to, community_to, "community_relation"))
        return 0;

    return RELATION_REGISTRY().GetCommunityRelation(community_from.index(), community_to.index());
}

void g_set_community_relation(LPCSTR comm_from, LPCSTR comm_to, int value)
{
    CHARACTER_COMMUNITY community_from;
    CHARACTER_COMMUNITY community_to;
    if (!script_community(comm_from, community_from, "set_community_relation") ||
        !script_community(comm_to, community_to, "set_community_relation"))
        return;

    RELATION_REGISTRY().SetCommunityRelation(community_from.index(), community_to.index(), value);
}

int g_first_community_relation(LPCSTR comm_from, LPCSTR comm_to)
{
    CHARACTER_COMMUNITY from, to;
    if (!script_community(comm_from, from, "first_community_relation") || !script_community(comm_to, to, "first_community_relation"))
        return 0;
    return factions().communities.first_relation(from.index(), to.index());
}

void g_forget_people(LPCSTR name)
{
    CHARACTER_COMMUNITY community;
    if (script_community(name, community, "forget_people"))
        RELATION_REGISTRY::ForgetPeople(community.index());
}

int g_get_general_goodwill_between(u16 from, u16 to)
{
    CHARACTER_GOODWILL presonal_goodwill = RELATION_REGISTRY().GetGoodwill(from, to);
    VERIFY(presonal_goodwill != NO_GOODWILL);

    CSE_ALifeTraderAbstract* from_obj = smart_cast<CSE_ALifeTraderAbstract*>(ai().alife().objects().object(from));
    CSE_ALifeTraderAbstract* to_obj = smart_cast<CSE_ALifeTraderAbstract*>(ai().alife().objects().object(to));

    if (!from_obj || !to_obj)
    {
        GEnv.ScriptEngine->script_log(LuaMessageType::Error,
            "RELATION_REGISTRY::get_general_goodwill_between  : cannot convert obj to CSE_ALifeTraderAbstract!");
        return (0);
    }
    CHARACTER_GOODWILL community_to_obj_goodwill = RELATION_REGISTRY().GetCommunityGoodwill(from_obj->Community(), to);
    CHARACTER_GOODWILL community_to_community_goodwill =
        RELATION_REGISTRY().GetCommunityRelation(from_obj->Community(), to_obj->Community());

    return presonal_goodwill + community_to_obj_goodwill + community_to_community_goodwill;
}

// Kept for old scripts, which compare the answer with 0x000A0000 and up: the renderer has all they test for.
u32 render_get_dx_level() { return 0x000A0001; }
CUISequencer* g_tutorial = nullptr;
CUISequencer* g_tutorial2 = nullptr;

void start_tutorial(LPCSTR name)
{
    // Skip any game tutorial on load screen
    if (load_screen_renderer.IsActive())
        return;

    if (g_tutorial)
    {
        VERIFY(!g_tutorial2);
        g_tutorial2 = g_tutorial;
    };

    g_tutorial = xr_new<CUISequencer>();
    g_tutorial->Start(name);
    if (g_tutorial2)
        g_tutorial->m_pStoredInputReceiver = g_tutorial2->m_pStoredInputReceiver;
}

void stop_tutorial()
{
    if (g_tutorial)
        g_tutorial->Stop();
}

LPCSTR translate_string(LPCSTR str) { return StringTable().translate(str).c_str(); }

// The folders of the languages in the order a text is asked for, the one in use first.
luabind::object language_order(lua_State* L)
{
    luabind::object folders = luabind::newtable(L);
    int count = 0;
    for (const xr_string& folder : Localization::order())
        folders[++count] = folder.c_str();
    return folders;
}

// Those the options offer: a list of { id = folder, title = name in the page of the texts }.
luabind::object offered_languages(lua_State* L)
{
    luabind::object offered = luabind::newtable(L);
    int count = 0;
    for (const Localization::Language& language : Localization::languages())
    {
        if (!language.offered)
            continue;
        luabind::object row = luabind::newtable(L);
        row["id"] = language.folder.c_str();
        row["title"] = Localization::title(language).c_str();
        offered[++count] = row;
    }
    return offered;
}

// What the game draws and what a file in UTF-8 says; a text that is so already stays.
luabind::string text_from_utf8(const luabind::string& text) { return Utf8ToPage(text).c_str(); }
luabind::string text_to_utf8(const luabind::string& text) { return IsUtf8(text) ? text : luabind::string(PageToUtf8(text).c_str()); }

bool has_active_tutotial() { return (g_tutorial != nullptr); }

// Alundaio: namespace level exports extension
// ability to update level netpacket
void g_send(NET_Packet& P, bool bReliable = false, bool bSequential = true, bool bHighPriority = false, bool bSendImmediately = false)
{
    Level().Send(P);
}

void u_event_gen(NET_Packet& packet, u32 event, u32 destination)
{
    packet.w_begin(M_EVENT);
    packet.w_u32(Level().timeServer());
    packet.w_u16(u16(event));
    packet.w_u16(u16(destination));
}

void u_event_send(NET_Packet& packet) { Level().Send(packet); }

//can spawn entities like bolts, phantoms, ammo, etc. which normally crash when using alife():create()
void spawn_section(pcstr sSection, Fvector3 vPosition, u32 LevelVertexID, u16 ParentID, bool bReturnItem = false)
{
    Level().spawn_item(sSection, vPosition, LevelVertexID, ParentID, bReturnItem);
}

//ability to get the target game_object at crosshair
CScriptGameObject* g_get_target_obj()
{
    const collide::rq_result RQ = HUD().GetCurrentRayQuery();
    if (RQ.O)
    {
        CGameObject* game_object = smart_cast<CGameObject*>(RQ.O);
        if (game_object)
            return game_object->lua_game_object();
    }
    return nullptr;
}

float g_get_target_dist()
{
    const collide::rq_result RQ = HUD().GetCurrentRayQuery();
    return RQ.range;
}

u32 g_get_target_element()
{
	const collide::rq_result RQ = HUD().GetCurrentRayQuery();
	if (RQ.element)
		return RQ.element;

	return 0;
}

u8 get_active_cam()
{
    CActor* actor = smart_cast<CActor*>(Level().CurrentViewEntity());
    if (actor)
        return (u8)actor->active_cam();

    return 255;
}

void set_active_cam(u8 mode)
{
    CActor* actor = smart_cast<CActor*>(Level().CurrentViewEntity());
    if (actor && mode <= eacMaxCam)
        actor->cam_Set((EActorCameras)mode);
}
//-Alundaio

void iterate_online_objects(luabind::functor<bool> functor)
{
    for (u16 i = 0; i < 0xffff; ++i)
    {
        CScriptGameObject* const object = found_by_scripts(Level().Objects.net_Find(i));
        if (object && functor(object))
            return;
    }
}

// The online objects a shape touches, found through the spatial index and not one by one; the functor stops the walk
// by returning true, as in iterate_online_objects. What lies in an inventory is in no place and is not among them.
static void iterate_objects(xr_vector<ISpatial*>& found, const luabind::functor<bool>& functor)
{
    xr_vector<u16> ids;
    ids.reserve(found.size());
    for (ISpatial* spatial : found)
        if (IGameObject* object = spatial->dcast_GameObject(); object && !object->getDestroy())
            ids.push_back(object->ID());
    // By id: the functor may do anything to the world.
    for (const u16 id : ids)
        if (CScriptGameObject* object = found_by_scripts(Level().Objects.net_Find(id)); object && functor(object))
            return;
}

void iterate_objects_in_sphere(const Fvector& center, float radius, luabind::functor<bool> functor)
{
    xr_vector<ISpatial*> found;
    g_pGamePersistent->SpatialSpace.q_sphere(found, u32(-1), center, radius);
    iterate_objects(found, functor);
}

// Along the axes of the world.
void iterate_objects_in_box(const Fvector& center, const Fvector& half_size, luabind::functor<bool> functor)
{
    xr_vector<ISpatial*> found;
    g_pGamePersistent->SpatialSpace.q_box(found, u32(-1), center, half_size);
    iterate_objects(found, functor);
}

// KD: raypick
bool ray_pick(const Fvector& start, const Fvector& dir, float range,
              collide::rq_target tgt, script_rq_result& script_R,
              CScriptGameObject* ignore_object)
{
    collide::rq_result R;
    IGameObject* ignore = nullptr;
    if (ignore_object)
        ignore = smart_cast<IGameObject*>(&(ignore_object->object()));
    if (Level().ObjectSpace.RayPick(start, dir, range, tgt, R, ignore))
    {
        script_R.set(R);
        return true;
    }
    return false;
}

// Graff46
void jump_to_level(const Fvector& m_position, u32 m_level_vertex_id, GameGraph::_GRAPH_ID m_game_vertex_id, const Fvector& m_angles)
{
    Level().ChangeLevel(m_game_vertex_id, m_level_vertex_id, m_position, m_angles);
}

// ---- script scenes (the ledge climb, the hand animations of the animation module) ----

// Read by CLevel::IR_OnKeyboardPress: only movement and the always-available keys pass while a
// scene runs. A plain global: the reader and the writer are different translation units.
bool g_da_block_all_except_movement = false;

static void scene_only_movekeys(bool b) { g_da_block_all_except_movement = b; }
static bool scene_only_movekeys_allowed() { return g_da_block_all_except_movement; }
static void scene_allow_ladder(bool b) { g_da_actor_allow_ladder = b; }

// Script-owned camera. Angles come as HPB, the convention device().cam_dir:getH()/getP() report,
// so a script can take the current direction, change it and hand it back. smoothing: 1 snaps
// (the script integrates its own path), 0 is the default, larger is softer. The actor is taken
// through Actor(), not the current entity: a vehicle or a pseudo-player may be controlled, the
// camera still belongs to the player.
static void scene_cam_set5(Fvector& position, Fvector& hpb, u32 smoothing, bool hud_enabled, bool hud_affect)
{
    CActor* actor = Actor();
    if (!actor)
        return;
    CDaScriptCamEffector* cam = actor->script_cam_init();
    cam->m_hpb.set(hpb);
    cam->m_position.set(position);
    cam->m_smoothing = smoothing;
    cam->m_hud_enabled = hud_enabled;
    cam->SetHudAffect(hud_affect);
}
static void scene_cam_set2(Fvector& p, Fvector& d) { scene_cam_set5(p, d, 0, false, false); }
static void scene_cam_set3(Fvector& p, Fvector& d, u32 sm) { scene_cam_set5(p, d, sm, false, false); }
static void scene_cam_set4(Fvector& p, Fvector& d, u32 sm, bool hud) { scene_cam_set5(p, d, sm, hud, false); }
static void scene_cam_remove()
{
    if (CActor* actor = Actor())
        actor->script_cam_remove();
}

// A world point on the 1024x768 UI grid (the grid every layout lives in). Behind the camera or
// off screen the x is -9999: zero is a legal coordinate, so it cannot mean "do not show".
static Fvector2 scene_world2ui3(Fvector pos, bool /*hud*/, bool allow_offscreen)
{
    Fmatrix world, res;
    world.identity();
    world.c = pos;
    res.mul(Device.mFullTransform, world);

    const float w = res._44_;
    const float x = res.c.x / w;
    const float y = res.c.y / w;
    const float z = res.c.z / w;

    if (!allow_offscreen)
    {
        if (z < 0.f || w < 0.f)
            return { -9999.f, 0.f };
        if (_abs(x) > 1.f || _abs(y) > 1.f)
            return { -9999.f, 0.f };
    }

    const float px = (1.f + x) * 0.5f * float(Device.dwWidth);
    const float py = (1.f - y) * 0.5f * float(Device.dwHeight);
    return { px / (float(Device.dwWidth) / UI_BASE_WIDTH), py / (float(Device.dwHeight) / UI_BASE_HEIGHT) };
}
static Fvector2 scene_world2ui1(Fvector pos) { return scene_world2ui3(pos, false, false); }
static Fvector2 scene_world2ui2(Fvector pos, bool hud) { return scene_world2ui3(pos, hud, false); }

// Hand scenes: hand 0 = right, 1 = left, 2 = both. Length in ms, 0 = nothing to play, so a
// script never waits for an animation that does not exist. The sixth argument stretches the
// cycle to the scene length.
static u32 scene_play_hud_motion7(
    u8 hand, pcstr item_name, pcstr anm_name, bool mix_in, float speed, u32 target_ms, u32 start_ms)
{
    return g_player_hud ? g_player_hud->scene_play(hand, item_name, anm_name, mix_in, speed, target_ms, start_ms) : 0;
}
static u32 scene_play_hud_motion6(u8 hand, pcstr item_name, pcstr anm_name, bool mix_in, float speed, u32 target_ms)
{
    return scene_play_hud_motion7(hand, item_name, anm_name, mix_in, speed, target_ms, 0);
}
static u32 scene_play_hud_motion5(u8 hand, pcstr item_name, pcstr anm_name, bool mix_in, float speed)
{
    return scene_play_hud_motion6(hand, item_name, anm_name, mix_in, speed, 0);
}
static u32 scene_get_motion_length(pcstr section, pcstr anm_name, float speed)
{
    return g_player_hud ? g_player_hud->scene_motion_length(section, anm_name, speed) : 0;
}
static void scene_stop_hud_motion()
{
    if (g_player_hud)
        g_player_hud->scene_stop();
}
// Hold the scene after its cycle ends, for as long as whatever asked for it needs it.
static void scene_hold_hud_motion()
{
    if (g_player_hud)
        g_player_hud->scene_hold();
}
// Is a scene standing right now. A held scene has no length to run out, so the script that put
// it up is the only one who knows - and after a save load it is not the same script.
static bool scene_hud_active()
{
    return g_player_hud && g_player_hud->scene_active();
}
// The ticket of the scene on the hands, 0 when there is none. A script reads it right after its
// play, keeps it, and hands it back to stop or hold ONLY its own scene: several modules play
// scenes on the same hands, and a stop from one used to end whatever another had put up. A
// ticket that no longer matches also says the hands were taken by someone else.
static u32 scene_hud_id()
{
    return g_player_hud ? g_player_hud->scene_id() : 0;
}
static void scene_stop_hud_scene(u32 id)
{
    if (g_player_hud)
        g_player_hud->scene_stop(id);
}
static void scene_hold_hud_scene(u32 id)
{
    if (g_player_hud)
        g_player_hud->scene_hold(id);
}

// XXX nitrocaster: one can export enum like class, without defining dummy type
template<typename T>
struct EnumCallbackType {};

void CLevel::script_register(lua_State* luaState)
{
    using namespace luabind;
    using namespace luabind::policy;

    module(luaState)
    [
        class_<CEnvDescriptor>("CEnvDescriptor")
            .def_readonly("fog_density", &CEnvDescriptor::fog_density)
            .def_readonly("far_plane", &CEnvDescriptor::far_plane),
        class_<CEnvironment>("CEnvironment")
            .def("current", current_environment)
            .def("wind_speed", env_wind_speed)
            .def("wind_direction", env_wind_direction)
            .def("wind_gust", env_wind_gust)
            .def("wind_at", env_wind_at)
            .def("wind_at_height", env_wind_at_height)
            .def("wind_exposure", env_wind_exposure)
            .def("wind_blast", env_wind_blast)
            .def("wind_press", env_wind_press)
            .def("wind_source", env_wind_source)
            .def("wind_hold", env_wind_hold)
            .def("wind_freeze", env_wind_freeze),
        class_<CRayPick>("ray_pick")
            .def(constructor<>())
            .def(constructor<Fvector&, Fvector&, float, collide::rq_target, CScriptGameObject*>())
            .def("set_position", &CRayPick::set_position)
            .def("set_direction", &CRayPick::set_direction)
            .def("set_range", &CRayPick::set_range)
            .def("set_flags", &CRayPick::set_flags)
            .def("set_ignore_object", &CRayPick::set_ignore_object)
            .def("query", &CRayPick::query)
            .def("get_result", &CRayPick::get_result)
            .def("get_object", &CRayPick::get_object)
            .def("get_distance", &CRayPick::get_distance)
            .def("get_element", &CRayPick::get_element),
        class_<script_rq_result>("rq_result")
            .def_readonly("object", &script_rq_result::O)
            .def_readonly("range", &script_rq_result::range)
            .def_readonly("element", &script_rq_result::element)
            .def_readonly("material_name", &script_rq_result::material_name)
            .def_readonly("material_flags", &script_rq_result::material_flags)
            .def_readonly("material_shoot_factor", &script_rq_result::material_shoot_factor)
            .def(constructor<>()),
        class_<EnumCallbackType<collide::rq_target>>("rq_target")
            .enum_("targets")
            [
                value("rqtNone", int(collide::rqtNone)),
                value("rqtObject", int(collide::rqtObject)),
                value("rqtStatic", int(collide::rqtStatic)),
                value("rqtShape", int(collide::rqtShape)),
                value("rqtObstacle", int(collide::rqtObstacle)),
                value("rqtBoth", int(collide::rqtBoth)),
                value("rqtDyn", int(collide::rqtDyn))
            ],
        class_<ESingleGameDifficulty>("game_difficulty")
            .enum_("game_difficulty")
            [
                value("novice",  int(egdNovice)),
                value("stalker", int(egdStalker)),
                value("veteran", int(egdVeteran)),
                value("master",  int(egdMaster))
            ]
    ];

    module(luaState, "level")
    [
        // X-Ray Extensions:
        def("get_target_obj", &g_get_target_obj),
        def("get_target_dist", &g_get_target_dist),
        def("get_target_element", &g_get_target_element), // Can get bone cursor is targeting
        def("get_actor_body_state", +[]() -> u32
        {
            if (!g_actor)
                return 0;
            return g_actor->MovingState();
        }),
        def("get_actor_body_state_wishful", +[]() -> u32
        {
            if (!g_actor)
                return 0;
            return g_actor->GetWishfulBodyState();
        }),
        def("get_fov", +[]
        {
            return g_fov;
        }),
        def("set_fov", +[](float fov)
        {
            g_fov = fov;
        }),
        def("show_minimap", +[]
        {
            CurrentGameUI()->UIMainIngameWnd->ShowZoneMap(true);
        }),
        def("hide_minimap", +[]
        {
            CurrentGameUI()->UIMainIngameWnd->ShowZoneMap(false);
        }),
        def("minimap_shown", +[]
        {
            return CurrentGameUI()->UIMainIngameWnd->IsZoneMapShown();
        }),

        //Alundaio: Extend level namespace exports
        def("u_event_gen", &u_event_gen),
        def("u_event_send", &u_event_send),
        def("send", &g_send) , //allow the ability to send netpacket to level
        def("spawn_item", &spawn_section),
        def("get_active_cam", &get_active_cam),
        def("set_active_cam", &set_active_cam),
        def("get_start_time", +[](lua_State* L) -> xrTime { return xrTime(LifeZone::StartSeen(L)); }),
        def("valid_vertex", +[](u32 level_vertex_id)
        {
            return ai().level_graph().valid_vertex_id(level_vertex_id);
        }),
        //Alundaio: END

        def("iterate_online_objects", &iterate_online_objects),
        def("gamepad_light", &GamepadFeel::HoldLight),
        def("iterate_objects_in_sphere", &iterate_objects_in_sphere),
        def("iterate_objects_in_box", &iterate_objects_in_box),
        // obsolete\deprecated
        def("object_by_id", get_object_by_id),
        def("object_remains", &object_remains),
        def("debug_object", get_object_by_name),
        def("debug_actor", tpfGetActor),
        def("check_object", check_object),

        def("get_weather", get_weather),
        def("press_action", &level_press_action),
        def("hold_action", &level_hold_action),
        def("release_action", &level_release_action),
        // Script-owned camera for scenes; the names the community's modded engines use.
        def("set_cam_custom_position_direction", &scene_cam_set2),
        def("set_cam_custom_position_direction", &scene_cam_set3),
        def("set_cam_custom_position_direction", &scene_cam_set4),
        def("set_cam_custom_position_direction", &scene_cam_set5),
        def("remove_cam_custom_position_direction", &scene_cam_remove),
        def("action_id", &level_action_id),
        def("set_weather", set_weather),
        def("set_weather_fx", set_weather_fx),
        def("start_weather_fx_from_time", start_weather_fx_from_time),
        def("is_wfx_playing", is_wfx_playing),
        def("get_wfx_time", get_wfx_time),
        def("stop_weather_fx", stop_weather_fx),
        def("timeline_phase", timeline_phase),
        def("timeline_phase", timeline_phase_at),
        def("timeline_time_to", timeline_time_to),
        def("timeline_time_to", timeline_time_to_at),
        def("timeline_value", timeline_value),
        def("timeline_value", timeline_value_at),

        def("environment", environment),
        def("get_season_k", get_season_k),
        def("set_season_k", set_season_k),
        def("season_day", season_day),
        def("season_choice", season_choice),
        def("climate_enabled", climate_enabled),
        def("climate_sky", climate_sky),
        def("climate_cycle", climate_cycle),
        def("climate_set_cycle", climate_set_cycle),
        def("climate_set_sky_driven", climate_set_sky_driven),
        def("climate_seed", climate_seed),
        def("climate_set_seed", climate_set_seed),
        def("climate_state_save", climate_state_save),
        def("climate_state_load", climate_state_load),
        def("air_temperature", air_temperature),
        def("sky_hours", sky_hours),
        def("snow_depth", snow_depth),
        def("ice_thickness", ice_thickness),

        def("set_time_factor", set_time_factor),
        def("get_time_factor", get_time_factor),
        def("hold_time_factor", hold_time_factor),
        def("release_time_factor", release_time_factor),
        def("usual_time_factor", usual_time_factor),

        def("set_game_difficulty", set_game_difficulty),
        def("get_game_difficulty", get_game_difficulty),

        def("get_time_days", get_time_days),
        def("get_time_hours", get_time_hours),
        def("get_time_minutes", get_time_minutes),
        def("change_game_time", change_game_time),

        def("high_cover_in_direction", high_cover_in_direction),
        def("low_cover_in_direction", low_cover_in_direction),
        def("vertex_in_direction", vertex_in_direction),
        def("rain_factor", rain_factor),
        def("get_rain_volume", get_rain_volume),
        def("get_rain_exposure", get_rain_exposure),
        def("rain_at", rain_at),
        def("wetness_at", wetness_at),
        def("snow_factor", snow_factor),
        def("patrol_path_exists", patrol_path_exists),
        def("vertex_position", vertex_position),
        def("valid_vertex_id", valid_vertex_id),
        def("name", +[]() { return g_pGameLevel ? Level().name().c_str() : ""; }),
        def("prefetch_sound", prefetch_sound),

        def("client_spawn_manager", get_client_spawn_manager),

        def("map_add_object_spot_ser", map_add_object_spot_ser),
        def("map_add_object_spot", map_add_object_spot),
        // def("map_add_object_spot_complex", map_add_object_spot_complex),
        def("map_remove_object_spot", map_remove_object_spot),
        def("map_has_object_spot", map_has_object_spot),
        def("map_has_free_object_spot", map_has_free_object_spot),
        def("map_change_spot_hint", map_change_spot_hint),

        def("start_stop_menu", start_stop_menu),
        def("add_dialog_to_render", add_dialog_to_render),
        def("remove_dialog_to_render", remove_dialog_to_render),
        def("main_input_receiver", main_input_receiver),
        def("hide_indicators", hide_indicators),
        def("hide_indicators_safe", hide_indicators_safe),

        def("show_indicators", show_indicators),
        def("show_weapon", show_weapon),
        def("add_call", ((void (*)(const luabind::functor<bool>&, const luabind::functor<void>&)) & add_call)),
        def("add_call",
            ((void (*)(const luabind::object&, const luabind::functor<bool>&, const luabind::functor<void>&)) &
                add_call)),
        def("add_call", ((void (*)(const luabind::object&, LPCSTR, LPCSTR)) & add_call)),
        def("remove_call", ((void (*)(const luabind::functor<bool>&, const luabind::functor<void>&)) & remove_call)),
        def("remove_call",
            ((void (*)(const luabind::object&, const luabind::functor<bool>&, const luabind::functor<void>&)) &
                remove_call)),
        def("remove_call", ((void (*)(const luabind::object&, LPCSTR, LPCSTR)) & remove_call)),
        def("remove_calls_for_object", remove_calls_for_object),
        def("present", is_level_present),
        def("disable_input", disable_input),
        def("disable_actions", disable_actions),
        def("enable_input", enable_input),
        def("spawn_phantom", spawn_phantom),

        def("get_bounding_volume", get_bounding_volume),

        def("iterate_sounds", &iterate_sounds1),
        def("iterate_sounds", &iterate_sounds2),
        def("get_snd_volume", &get_snd_volume),
        def("set_snd_volume", &set_snd_volume),
        def("set_scene_hud_fov", &set_scene_hud_fov),
        def("has_sound_state", &has_sound_state),
        def("get_sound_state", &get_sound_state),
        def("set_sound_state", &set_sound_state),
        def("set_sound_state", &set_sound_state_of),
        def("set_ambient_volume", &set_ambient_volume),

        def("add_cam_effector", &add_cam_effector),
        def("add_cam_effector2", &add_cam_effector2),
        def("add_cam_effector2", +[](pcstr fn, int id, bool cyclic, pcstr cb_func)
        {
            add_cam_effector2(fn, id, cyclic, cb_func, 0.0f);
        }),
        def("add_cam_effector3", &add_cam_effector3),

        def("remove_cam_effector", &remove_cam_effector),
        def("add_pp_effector", &add_pp_effector),
        def("set_pp_effector_factor", &set_pp_effector_factor),
        def("set_pp_effector_factor", &set_pp_effector_factor2),
        def("remove_pp_effector", &remove_pp_effector),

        def("add_complex_effector", &add_complex_effector),
        def("remove_complex_effector", &remove_complex_effector),

        def("vertex_id", +[](Fvector position) -> u64
        {
            // Original luabind converts 4294967295 (which is u32(-1)) to 4294967296. The sum has
            // to be taken in 64 bits: in u32 it wraps to 0, and "no vertex" reaches Lua as vertex 0
            // - a real node in a corner of the map that every script-side guard lets through.
            const u32 id = ai().level_graph().vertex_id(position);
            return id == u32(-1) ? u64(id) + 1 : u64(id); // reproduce original behaviour
        }),
        def("game_id", +[]() -> u32 { return eGameIDSingle; }),
        def("ray_pick", &ray_pick)
    ];

    module(luaState, "actor_stats")
    [
        def("add_points", &add_actor_points),
        def("add_points_str", &add_actor_points_str),
        def("get_points", &get_actor_points)
    ];

    module(luaState)
    [
        def("command_line", &command_line),
        def("IsGameTypeSingle", (bool (*)())&IsGameTypeSingle),
        def("IsDynamicMusic", &IsDynamicMusic),
        def("render_get_dx_level", &render_get_dx_level),
        def("IsImportantSave", &IsImportantSave)
    ];

    module(luaState, "relation_registry")
    [
        def("community_goodwill", &g_community_goodwill),
        def("set_community_goodwill", &g_set_community_goodwill),
        def("change_community_goodwill", &g_change_community_goodwill),

        def("community_relation", &g_get_community_relation),
        def("set_community_relation", &g_set_community_relation),
        def("get_general_goodwill_between", &g_get_general_goodwill_between),
        def("first_community_relation", &g_first_community_relation),
        // game_object.friend, neutral or enemy: what the engine makes of an attitude.
        def("relation_type", +[](const int attitude) { return u32(RELATION_REGISTRY::TypeOf(attitude)); }),
        // The step a rank stands on as [game_relations] rating names it, and the word a reputation is called.
        def("rank_name", +[](const int rank) { return factions().ranks.name(factions().ranks.step(rank)).c_str(); }),
        def("reputation_name", &InventoryUtilities::GetReputationAsText),
        def("forget_people", &g_forget_people),
        def("reset", &RELATION_REGISTRY::Reset)
    ];

    module(luaState, "game")
    [
        class_<xrTime>("CTime")
            .enum_("date_format")
            [
                value("DateToDay", int(InventoryUtilities::edpDateToDay)),
                value("DateToMonth", int(InventoryUtilities::edpDateToMonth)),
                value("DateToYear", int(InventoryUtilities::edpDateToYear))
            ]
            .enum_("time_format")
            [
                value("TimeToHours", int(InventoryUtilities::etpTimeToHours)),
                value("TimeToMinutes", int(InventoryUtilities::etpTimeToMinutes)),
                value("TimeToSeconds", int(InventoryUtilities::etpTimeToSeconds)),
                value("TimeToMilisecs", int(InventoryUtilities::etpTimeToMilisecs))
            ]
            .def(constructor<>())
            .def(constructor<const xrTime&>())
            .def(const_self < xrTime())
            .def(const_self <= xrTime())
            .def(const_self > xrTime())
            .def(const_self >= xrTime())
            .def(const_self == xrTime())
            .def(self + xrTime())
            .def(self - xrTime())

            .def("diffSec", &xrTime::diffSec_script)
            .def("add", &xrTime::add_script)
            .def("sub", &xrTime::sub_script)

            .def("setHMS", &xrTime::setHMS)
            .def("setHMSms", &xrTime::setHMSms)
            .def("set", &xrTime::set)
            .def("get", &xrTime::get, policy_list<out_value<2>, out_value<3>, out_value<4>,
                                          out_value<5>, out_value<6>, out_value<7>, out_value<8>>())
            .def("dateToString", &xrTime::dateToString)
            .def("timeToString", &xrTime::timeToString),

        // declarations
        def("time", get_time),
        def("get_game_time", get_time_struct),

        def("start_tutorial", &start_tutorial),
        def("stop_tutorial", &stop_tutorial),
        def("has_active_tutorial", &has_active_tutotial),
        def("active_tutorial_name", +[](){ return g_tutorial->GetTutorName(); }),
        def("translate_string", &translate_string),
        def("reload_language", +[]() { StringTable().ReloadLanguage(); }),
        def("language_order", &language_order),
        def("languages", &offered_languages),
        def("text_from_utf8", &text_from_utf8),
        def("text_to_utf8", &text_to_utf8),
        def("log_stack_trace", static_cast<void (*)(const char*)>(&xrDebug::LogStackTrace)),
        def("jump_to_level", +[](pcstr level_name)
        {
            if (!ai().game_graph().header().level_exist(level_name))
            {
                GEnv.ScriptEngine->script_log(LuaMessageType::Error,
                    "game.jump_to_level: cannot jump to level '%s' – it doesn't exist", level_name);
                return;
            }
            ai().alife().jump_to_level(level_name);
        }),
        def("jump_to_level", &jump_to_level),
        def("jump_to_level", +[](const Fvector& m_position, u32 m_level_vertex_id, GameGraph::_GRAPH_ID m_game_vertex_id)
        {
            jump_to_level(m_position, m_level_vertex_id, m_game_vertex_id, {});
        }),
        // Script scenes: the input gate, the ladder gate, world-to-UI and the hand scenes.
        def("only_allow_movekeys", &scene_only_movekeys),
        def("only_movekeys_allowed", &scene_only_movekeys_allowed),
        def("set_actor_allow_ladder", &scene_allow_ladder),
        def("world2ui", &scene_world2ui1),
        def("world2ui", &scene_world2ui2),
        def("world2ui", &scene_world2ui3),
        def("play_hud_motion", &scene_play_hud_motion5),
        def("play_hud_motion", &scene_play_hud_motion6),
        def("play_hud_motion", &scene_play_hud_motion7),
        def("get_motion_length", &scene_get_motion_length),
        def("stop_hud_motion", &scene_stop_hud_motion),
        def("hold_hud_motion", &scene_hold_hud_motion),
        def("scene_active", &scene_hud_active),
        def("hud_scene_id", &scene_hud_id),
        def("stop_hud_scene", &scene_stop_hud_scene),
        def("hold_hud_scene", &scene_hold_hud_scene)
    ];
}
