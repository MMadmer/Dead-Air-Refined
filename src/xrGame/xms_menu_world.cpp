// Copyright (c) 2026 Grizzly
// Released under the MIT licence, see License.txt
#include "StdAfx.h"
#include "xms_menu_world.h"

#include "Level.h"
#include "xms_level_dress.h"
#include "xrCore/XMS/xms_core.h"
#include "xrCore/XMS/xms_level_things.h"
#include "xrEngine/CameraBase.h"
#include "xrEngine/CameraManager.h"
#include "xrEngine/Environment.h"
#include "xrEngine/IGame_Level.h"
#include "xrEngine/IGame_Persistent.h"
#include "xrMaterialSystem/GameMtlLib.h"

#include <ctime>
#include <optional>

namespace
{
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
          m_camera_name(screen.camera), m_time(screen.time), m_weather(screen.weather)
    {
    }
    ~CMenuWorld() override { m_dress.Clear(); }

    bool Open(int level_id)
    {
        g_pGamePersistent->LoadBegin();
        g_pGamePersistent->LoadShow();
        g_pGamePersistent->LoadTitle("st_loading_menu_world", false, m_level);
        LoadWorld(u32(level_id));

        XMS::LevelThings things;
        XMS::ReadLevelThings(m_level.c_str(), things);
        m_dress.Load(things, true);
        PickCamera(things);
        if (!m_weather.empty())
            g_pGamePersistent->Environment().SetWeather(m_weather.c_str(), true);
        m_shown_at = time(nullptr);
        g_pGamePersistent->Environment().SetGameTime(GetEnvironmentGameDayTimeSec(), GetEnvironmentTimeFactor());

        g_pGamePersistent->LoadEnd();
        g_pGamePersistent->ShowLoadingScreen(false);
        bReady = true;
        Device.seqFrame.Add(this);
        Device.seqRender.Add(this);
        return true;
    }

    bool Same(const XMS::Module& module, const XMS::ScreenDecl& screen) const
    {
        return m_module == &module && m_level == screen.world.c_str() && m_camera_name == screen.camera;
    }
    // A screen of the same level and camera takes the world as it is: only its time and weather are its own.
    void Retime(const XMS::ScreenDecl& screen)
    {
        m_screen = screen.id;
        m_time = screen.time;
        m_shown_at = time(nullptr);
        if (!screen.weather.empty() && screen.weather != m_weather)
            g_pGamePersistent->Environment().SetWeather(screen.weather.c_str(), true);
        m_weather = screen.weather;
    }

    void Describe() const
    {
        const u32 day_s = u32(GetEnvironmentGameDayTimeSec());
        Msg("* menu world: %s, of %s.%s, camera %s at %.2f %.2f %.2f looking %.2f %.2f %.2f, fov %.1f, %02u:%02u, weather %s",
            m_level.c_str(), m_module->id.c_str(), m_screen.c_str(), m_camera_label.c_str(), m_eye.x, m_eye.y, m_eye.z,
            m_look.x, m_look.y, m_look.z, m_fov, day_s / 3600, day_s / 60 % 60,
            g_pGamePersistent->Environment().CurrentWeatherName.c_str());
        m_dress.Describe();
    }

    // IGame_Level
    shared_str name() const override { return m_level; }
    void GetLevelInfo(CServerInfo*) override {}
    bool net_Start(const char*, const char*) override { return false; }
    void net_Load(const char*) override {}
    void net_Save(const char*) override {}
    void net_Stop() override {}
    void net_Update() override {}
    void Load_GameSpecific_CFORM(CDB::TRI* tris, u32 count) override { CLevel::RemapCFORMMaterials(tris, count); }
    void Load_GameSpecific_CFORM_Serialize(IWriter& writer) override { writer.w_u32(GMLib.GetLibraryCrc32()); }
    bool Load_GameSpecific_CFORM_Deserialize(IReader& reader) override
    {
        return GMLib.GetLibraryCrc32() == reader.r_u32();
    }
    void Load_GameSpecific_CFORM_SetMaterials(CDB::TRI* tris, u32 count, xr_map<u16, shared_str>& materials) override
    {
        CLevel::SetCFORMMaterials(tris, count, materials);
    }
    shared_str OpenDemoFile(const char*) override { return {}; }
    void net_StartPlayDemo() override {}
    void OnEvent(EVENT, u64, u64) override {}

    // The player's date, so the season and the ice are the day's; the screen's time of day, or the player's
    // clock, going on from when the world was shown.
    u64 GetEnvironmentGameTime() const override
    {
        const time_t now = time(nullptr);
        tm local{};
        localtime_s(&local, &now);
        const u64 day_s = m_time >= 0 ? (u64(m_time) * 60 + u64(now - m_shown_at)) % 86400 :
                                        u64(local.tm_hour * 3600 + local.tm_min * 60 + local.tm_sec);
        return days_since_year_one(local.tm_year + 1900, local.tm_mon + 1, local.tm_mday) * 86400000ull + day_s * 1000;
    }
    float GetEnvironmentTimeFactor() const override { return 1.f; }
    void SetEnvironmentTimeFactor(float) override {}
    void SetEnvironmentGameTimeFactor(u64 const&, float const&) override {}
    float GetEnvironmentGameDayTimeSec() const override { return float(GetEnvironmentGameTime() % 86400000ull) / 1000.f; }

    void OnFrame() override
    {
        ZoneScoped;
        if (Device.Paused())
            return;
        Cameras().Update(m_eye, m_look, m_up, m_fov, 1.f,
            g_pGamePersistent->Environment().CurrentEnv.far_plane,
            CCameraBase::flPositionRigid | CCameraBase::flDirectionRigid);
        g_pGamePersistent->Environment().SetGameTime(GetEnvironmentGameDayTimeSec(), GetEnvironmentTimeFactor());
        m_dress.Update();
        m_dress.UpdateSounds(u32(GetEnvironmentGameDayTimeSec() * 1000.f));
    }

private:
    // The camera the screen names, else the level's first; a level that names none is looked at from above
    // the middle of its box.
    void PickCamera(const XMS::LevelThings& things)
    {
        const XMS::LevelCamera* chosen = nullptr;
        for (const XMS::LevelCamera& c : things.cameras)
            if (m_camera_name.empty() ? !chosen : 0 == _stricmp(c.name.c_str(), m_camera_name.c_str()))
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
        m_look.set(0.f, -0.5f, 1.f).normalize();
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
    s32 m_time;
    xr_string m_weather;
    time_t m_shown_at{};
    Fvector m_eye{};
    Fvector m_look{0.f, 0.f, 1.f};
    Fvector m_up{0.f, 1.f, 0.f};
    float m_fov{55.f};
    XmsLevelDress m_dress;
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
