// Copyright (c) 2026 Grizzly
// Released under the MIT licence, see License.txt
#include "StdAfx.h"
#include "xrCore/Platform/System.h"
#include "interface/xms_menu_world.h"
#include "level/da_snow_bake.h"
#include "level/level_particles.h"
#include "object/da_snow_deformers.h"

#include "object/Level.h"
#include "object/ParticlesObject.h"
#include "level/xms_level_dress.h"
#include "xrXms/xms_core.h"
#include "xrXms/xms_level_things.h"
#include "xrCore/Tuning.h"
#include "xrEngine/CameraBase.h"
#include "xrEngine/camera/CameraRig.h"
#include "xrEngine/Environment.h"
#include "xrEngine/da_climate.h"
#include "xrEngine/da_season.h"
#include "xrEngine/IGame_Level.h"
#include "xrEngine/IGame_Persistent.h"
#include "xrEngine/ILoadingScreen.h"
#include "xrMaterialSystem/GameMtlLib.h"

#include <ctime>
#include <optional>
#include "xrCDB/xr_area.h"
#include "xrEngine/env/EnvironmentFrame.h"
#include "xrEngine/env/Weather.h"
#include "xrEngine/env/WeatherFrame.h"
#include "xrEngine/Load/LoadGraph.h"

namespace
{
struct UnnamedCamera
{
    Fvector look;
    float fov;
    void Read(const Tuning::Section& in)
    {
        in(look, "look");
        in(fov, "fov");
    }
};
const Tuning::Table<UnnamedCamera> g_unnamed_camera{"engine_menu_world"};

// Days from 1 January of year 1 to the given date, the clock the game counts its time in.
u64 days_since_year_one(int year, int month, int day)
{
    static constexpr int before[12] = {0, 31, 59, 90, 120, 151, 181, 212, 243, 273, 304, 334};
    const u64 y = u64(year - 1);
    const bool leap = (year % 4 == 0 && year % 100 != 0) || year % 400 == 0;
    return 365 * y + y / 4 - y / 100 + y / 400 + u64(before[month - 1] + day - 1) + (leap && month > 2 ? 1 : 0);
}

class CMenuWorld final : public IGame_Level
{
public:
    CMenuWorld(const XMS::Module& module, const XMS::ScreenDecl& screen)
        : IGame_Level(false), m_module(&module), m_screen(screen.id), m_level(screen.world.c_str()),
          m_camera_name(screen.camera)
    {
        Start(screen);
    }
    ~CMenuWorld() override
    {
        for (CParticlesObject*& p : m_effects)
            CParticlesObject::Destroy(p);
        m_effects.clear();
        m_dress.Clear();
        da_season_hold(-1.f);
        da_climate_hold(-1);
    }

    void Open(int level_id)
    {
        g_pGamePersistent->LoadBegin();
        // the menu's world as the game starts: the game's start screen stands for the loading screen
        g_pGamePersistent->m_pLoadingScreen->SetMainMenuLoading(m_level.c_str());
        g_pGamePersistent->LoadShow();
        g_pGamePersistent->LoadTitle("st_loading_menu_world", false, m_level);
        // before the level's textures load: they wear the season the world shows
        UpdateDate();

        // The same steps as a level of the game has them, without the game's.
        xray::load::Graph& load = g_pGamePersistent->LoadPlan();
        load.add({.name = "the level is found", .work = [level_id] { g_pGamePersistent->Level_Set(u32(level_id)); }});
        PlanWorld(load);
        load.add({.name = "the world's fields", .needs = {IRender::LEVEL_STANDS}, .lane = xray::load::Lane::Beside,
            .work = [this] { da_bake_world_fields(ObjectSpace); }});
        load.add({.name = "the scene", .work = [this] { LoadScene(); }});
        load.add({.name = "the weather", .work = [this]
        {
            Start(m_rules);
            UpdateDate();
            UpdateWeather(true);
            env::services().weather.SetClock(GetEnvironmentGameDayTimeSec(), GetEnvironmentTimeFactor());
        }});
        g_pGamePersistent->LoadStart();
        g_pGamePersistent->LoadRun();

        g_pGamePersistent->LoadEnd();
        g_pGamePersistent->ShowLoadingScreen(false);
        bReady = true;
        SetUpdates(true);
        SetDrawn(true);
    }

    bool Same(const XMS::Module& module, const XMS::ScreenDecl& screen) const
    {
        return m_module == &module && m_level == screen.world.c_str() && m_camera_name == screen.camera;
    }
    // A screen of the same level and camera takes the world as it is: only its clock, date and weather are its own.
    void Retime(const XMS::ScreenDecl& screen)
    {
        m_screen = screen.id;
        Start(screen);
        UpdateDate();
        UpdateWeather(true);
    }

    void Describe() const
    {
        const u32 day_s = u32(GetEnvironmentGameDayTimeSec());
        static constexpr pcstr dates[] = {"the player's", "the computer's", "the screen's"};
        const tm date = Date();
        Msg("* menu world: %s, of %s.%s, camera %s at %.2f %.2f %.2f looking %.2f %.2f %.2f, fov %.1f, %02u:%02u (clock %s, x%g), "
            "%04d-%02d-%02d (%s date%s), season day %.1f, weather %s (%u of the screen's, %g h each%s, by %s)",
            m_level.c_str(), m_module->id.c_str(), m_screen.c_str(), m_camera_label.c_str(), m_eye.x, m_eye.y, m_eye.z,
            m_look.x, m_look.y, m_look.z, m_fov, day_s / 3600, day_s / 60 % 60, m_rules.clock_runs ? "runs" : "stands",
            m_rules.clock_speed, date.tm_year + 1900, date.tm_mon + 1, date.tm_mday, dates[m_rules.date],
            m_rules.date == XMS::ScreenDecl::DateFixed && !m_rules.days_run ? ", held" : "", da_season_day(),
            env::services().weather.Name().c_str(), u32(m_rules.weathers.size()),
            m_rules.WeatherHours(), m_rules.weather_shuffle ? ", shuffled" : "",
            da_climate_enabled() ? "the climate" : "AtmosFear");
        Msg("* menu world: %u effect(s) of the level's own", u32(m_effects.size()));
        m_dress.Describe();
    }

    // IGame_Level
    shared_str name() const override { return m_level; }
    bool net_Start(const char*, const char*) override { return false; }
    void net_Stop() override {}
    void net_Update() override {}
    void Load_GameSpecific_CFORM(CDB::TRI* tris, u32 count) override { CLevel::RemapCFORMMaterials(tris, count); }
    void Load_GameSpecific_CFORM_SetMaterials(CDB::TRI* tris, u32 count, xr_map<u16, shared_str>& materials) override
    {
        CLevel::SetCFORMMaterials(tris, count, materials);
    }
    void OnEvent(EVENT, u64, u64) override {}

    // The world's date and clock as the screen's rules make them (Start).
    u64 GetEnvironmentGameTime() const override
    {
        const tm date = Date();
        const double day_s = std::fmod(Clock(), 86400.0);
        return days_since_year_one(date.tm_year + 1900, date.tm_mon + 1, date.tm_mday) * 86400000ull + u64(day_s * 1000.0);
    }
    float GetEnvironmentTimeFactor() const override { return 1.f; }
    void SetEnvironmentTimeFactor(float) override {}
    void SetEnvironmentGameTimeFactor(u64 const&, float const&) override {}
    float GetEnvironmentGameDayTimeSec() const override { return float(GetEnvironmentGameTime() % 86400000ull) / 1000.f; }

    // Drawn only under the main menu: the menu may be away for a while (the credits) and keeps the world for its return.
    void OnRender() override
    {
        if (g_pGamePersistent->IsMainMenuActive())
            IGame_Level::OnRender();
    }

    void OnFrame() override
    {
        // The view is the world's own even on a paused frame.
        CameraPose view;
        view.look(m_look, m_up);
        view.position = m_eye;
        view.fov = m_fov;
        view.far_plane = env::frame().weather.far_plane;
        Cameras().update(view, this, ViewOf::Another);
        if (Device.Paused())
            return;
        UpdateDate();
        UpdateWeather(false);
        env::services().weather.SetClock(GetEnvironmentGameDayTimeSec(), GetEnvironmentTimeFactor());
        if (m_effects_gone)
            PlayEffects();
        m_dress.Update();
        m_dress.UpdateSounds(u32(GetEnvironmentGameDayTimeSec() * 1000.f));
        da_snow_deform_dress();
    }

private:
    void LoadScene()
    {
        LoadEffects();
        XMS::LevelThings things;
        XMS::ReadLevelThings(m_level.c_str(), things);
        m_dress.Load(things, true);
        PickCamera(things);
    }

    // The level's own effects (level.ps_static), played where its file puts them, as a level of the game plays them.
    void LoadEffects()
    {
        string_path path;
        if (!FS.exist(path, "$level$", "level.ps_static"))
            return;
        IReader* file = FS.r_open(path);
        if (!file)
            return;
        u32 version = 0;
        u32 chunk = 0;
        for (IReader* it = file->open_chunk_iterator(chunk); it; it = file->open_chunk_iterator(chunk, it))
        {
            if (chunk == 0 && it->length() == sizeof(u32))
            {
                version = it->r_u32();
                continue;
            }
            if (version > 0)
                it->r_u16(); // the game types it is for: a world of the menu shows every one
            string256 name;
            it->r_stringZ(name, sizeof(name));
            Effect& e = m_effect_list.emplace_back();
            e.name = name;
            it->r(&e.at, sizeof(Fmatrix));
            e.at.c.y += g_level_particles->lift;
        }
        FS.r_close(file);
        PlayEffects();
    }

    void PlayEffects()
    {
        for (const Effect& e : m_effect_list)
        {
            CParticlesObject* effect = CParticlesObject::Create(e.name.c_str(), FALSE, false);
            effect->UpdateParent(e.at, Fvector().set(0.f, 0.f, 0.f));
            effect->Play(false);
            m_effects.push_back(effect);
        }
        m_effects_gone = false;
    }

public:
    // A disconnect (the game quit from the menu, a typed command) deletes every effect the game plays: the world
    // gives its own back before it and plays them again on its next frame.
    void LetEffectsGo()
    {
        for (CParticlesObject*& p : m_effects)
            CParticlesObject::Destroy(p);
        m_effects.clear();
        m_dress.LetEffectsGo();
        m_effects_gone = !m_effect_list.empty();
    }

private:

    // The screen's rules from now: where the clock starts and on which day, the order of its weathers.
    void Start(const XMS::ScreenDecl& rules)
    {
        static constexpr int before[12] = {0, 31, 59, 90, 120, 151, 181, 212, 243, 273, 304, 334};
        m_rules = rules;
        da_climate_hold(m_rules.weather_engine);
        const time_t now = time(nullptr);
        const tm local = Platform::local_time(now);
        m_start_s = m_rules.time >= 0 ? u32(m_rules.time) * 60 : u32(local.tm_hour * 3600 + local.tm_min * 60 + local.tm_sec);
        m_start_date = local;
        if (m_rules.date == XMS::ScreenDecl::DateFixed)
        {
            int month = 0;
            while (month < 11 && before[month + 1] <= m_rules.date_day)
                ++month;
            m_start_date.tm_mon = month;
            m_start_date.tm_mday = m_rules.date_day - before[month] + 1;
        }
        // noon: a day stays the day it is whatever the summer time does
        m_start_date.tm_hour = 12, m_start_date.tm_min = m_start_date.tm_sec = 0, m_start_date.tm_isdst = -1;
        m_since.Start();
        m_held_day = -2;
        m_weather_step = u32(-1);
        m_weather_pass = u32(-1);
        m_weather_seed = u32(now);
    }

    // The world's clock in seconds after the midnight of the day it started on.
    double Clock() const
    {
        const double run = m_rules.clock_runs ? double(m_since.GetElapsed_sec()) * m_rules.clock_speed : 0.0;
        return double(m_start_s) + run;
    }

    // The world's date: its first day, and the days its clock has passed unless the screen holds a day of its own.
    tm Date() const
    {
        tm date = m_start_date;
        if (m_rules.date != XMS::ScreenDecl::DateFixed || m_rules.days_run)
            date.tm_mday += s32(Clock() / 86400.0);
        mktime(&date);
        return date;
    }

    // The season the world shows: the date's day of the year at noon, or the player's when the screen leaves it to
    // the game's options. Asked again only when the date moves.
    void UpdateDate()
    {
        static constexpr int before[12] = {0, 31, 59, 90, 120, 151, 181, 212, 243, 273, 304, 334};
        s32 day = -1;
        if (m_rules.date != XMS::ScreenDecl::DatePlayer)
        {
            const tm date = Date();
            day = std::min(before[date.tm_mon] + date.tm_mday - 1, 364);
        }
        if (day == m_held_day)
            return;
        m_held_day = day;
        da_season_hold(day >= 0 ? float(day) + 0.5f : -1.f);
    }

    // The screen's weathers: the first at once, then the next each `weather_hours` of a running clock, blended in by
    // the environment; a shuffled list is drawn again each pass.
    void UpdateWeather(bool at_once)
    {
        const xr_vector<xr_string>& list = m_rules.weathers;
        if (list.empty())
            return;
        const u32 n = u32(list.size());
        const double run = Clock() - double(m_start_s);
        const u32 step = n > 1 ? u32(run / (double(m_rules.WeatherHours()) * 3600.0)) : 0;
        if (step == m_weather_step && !at_once)
            return;
        m_weather_step = step;
        const u32 pass = step / n;
        if (pass != m_weather_pass)
        {
            m_weather_pass = pass;
            m_weather_order.resize(n);
            for (u32 i = 0; i < n; ++i)
                m_weather_order[i] = i;
            if (m_rules.weather_shuffle)
            {
                LegacyRandom random(s32(m_weather_seed + pass * 7919u));
                for (u32 i = n - 1; i > 0; --i)
                    std::swap(m_weather_order[i], m_weather_order[u32(random.randI(s32(i + 1)))]);
            }
        }
        const xr_string& name = list[m_weather_order[step % n]];
        env::services().weather.SetCycle(name.c_str(), at_once);
    }

    // The camera the screen names, else the level's first; a level that names none is looked at from above
    // the middle of its box.
    void PickCamera(const XMS::LevelThings& things)
    {
        const XMS::LevelCamera* chosen = nullptr;
        for (const XMS::LevelCamera& c : things.cameras)
            if (m_camera_name.empty() ? !chosen : 0 == xr_stricmp(c.name.c_str(), m_camera_name.c_str()))
                chosen = &c;
        if (chosen)
        {
            m_eye = chosen->position;
            m_look = chosen->direction;
            m_fov = chosen->fov;
            m_camera_label = chosen->name;
            Orient(chosen->bank);
            return;
        }
        if (!m_camera_name.empty())
            Msg("! [screens] %s.%s: the level %s has no camera [%s]", m_module->id.c_str(), m_screen.c_str(),
                m_level.c_str(), m_camera_name.c_str());
        const Fbox& box = ObjectSpace.GetBoundingVolume();
        box.getcenter(m_eye);
        m_eye.y = box.vMax.y;
        m_look.set(g_unnamed_camera->look).normalize();
        m_camera_label = "over the middle";
        Orient(0.f);
    }

    // The camera's up from its heading, pitch and bank, as a turned object's: a camera that looks straight
    // down or up still has one.
    void Orient(float bank)
    {
        Fmatrix turn;
        turn.setHPB(atan2f(-m_look.x, m_look.z), asinf(clampr(m_look.y, -1.f, 1.f)), bank);
        m_up = turn.j;
    }

    const XMS::Module* m_module;
    xr_string m_screen;
    shared_str m_level;
    xr_string m_camera_name;
    xr_string m_camera_label;
    XMS::ScreenDecl m_rules;
    CTimer m_since;
    u32 m_start_s{};
    tm m_start_date{};
    s32 m_held_day{-2};
    u32 m_weather_step{u32(-1)};
    u32 m_weather_pass{u32(-1)};
    u32 m_weather_seed{};
    xr_vector<u32> m_weather_order;
    Fvector m_eye{};
    Fvector m_look{0.f, 0.f, 1.f};
    Fvector m_up{0.f, 1.f, 0.f};
    float m_fov{g_unnamed_camera->fov};
    XmsLevelDress m_dress;
    xr_vector<CParticlesObject*> m_effects;
    struct Effect
    {
        shared_str name;
        Fmatrix at;
    };
    xr_vector<Effect> m_effect_list;
    bool m_effects_gone{};
};

CMenuWorld* g_world{};
struct Request
{
    const XMS::Module* module{};
    XMS::ScreenDecl screen;
};
std::optional<Request> g_request;
} // namespace

namespace XmsMenuWorld
{
bool Show(const XMS::Module& module, const XMS::ScreenDecl& screen)
{
    if (g_world && g_world->Same(module, screen))
    {
        g_world->Retime(screen);
        return true;
    }
    Hide();
    if (g_pGameLevel || screen.world.empty())
        return false;
    g_request = Request{&module, screen};
    return true;
}

void Pump()
{
    if (!g_request)
        return;
    const Request request = *g_request;
    g_request.reset();
    if (g_pGameLevel)
        return;
    const XMS::Module& module = *request.module;
    const XMS::ScreenDecl& screen = request.screen;
    const int level_id = g_pGamePersistent->Level_ID(screen.world.c_str(), "1.0", false);
    if (level_id < 0)
    {
        Msg("! [screens] %s.%s: the game has no level [%s]", module.id.c_str(), screen.id.c_str(), screen.world.c_str());
        return;
    }
    // What the level is dressed with is the screen's module's, whatever the modes of a game would take.
    XMS::SetLevelThingsOwner(&module);
    g_world = xr_new<CMenuWorld>(module, screen);
    const u32 started = Device.TimerAsync();
    g_world->Open(level_id);
    Msg("* [screens] menu world %s of %s.%s up in %u ms", screen.world.c_str(), module.id.c_str(), screen.id.c_str(),
        Device.TimerAsync() - started);
    g_world->Describe();
}

void Hide()
{
    g_request.reset();
    if (!g_world)
        return;
    xr_delete(g_world);
    // its effects are only marked for deletion: nothing of the menu would ever delete them
    g_pGamePersistent->destroy_particles(true);
    XMS::SetLevelThingsOwner(nullptr);
    Msg("* [screens] menu world gone");
}

void OnDisconnect()
{
    if (g_world)
        g_world->LetEffectsGo();
}

bool Shown() { return g_world && g_world->bReady; }
bool Wanted() { return g_world || g_request; }

void Describe()
{
    if (g_world)
        g_world->Describe();
    else
        Msg("* menu world: none");
}
} // namespace XmsMenuWorld
