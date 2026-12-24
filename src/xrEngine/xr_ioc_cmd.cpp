#include "stdafx.h"
#include "xrCore/Animation/AnimationBlendSettings.hpp"
#include "xrCore/Debug/CrashReport.h"
#include "xrCore/Hitches.h"
#include "xrCore/SettingsFile.h"
#include "IGame_Level.h"

#include "XR_IOConsole.h"
#include "da_watchdog.h"
#include "xr_ioc_cmd.h"

#include "camera/CameraRig.h"
#include "Environment.h"
#include "IGame_Persistent.h"
#include "da_season.h"
#include "da_climate.h"

namespace
{
// Every weather cycle the environment loaded, by name: what set_weather accepts. The names
// live in packed configs, so the log is the only place a QA rig can read them from.
class CCC_WeatherList : public IConsole_Command
{
public:
    CCC_WeatherList(pcstr name) : IConsole_Command(name) { bEmptyArgsHandled = true; }
    void Execute(pcstr) override
    {
        if (!g_pGamePersistent)
            return;
        const env::Weather& weather = g_pGamePersistent->Environment().weather;
        for (const auto& cycle : weather.cycles)
            Msg("* [weather] cycle '%s' (%zu descriptors)", cycle.first.c_str(), cycle.second.size());
        for (const auto& fx : weather.effects)
            Msg("* [weather] fx '%s'", fx.first.c_str());
    }
};

class CCC_WindSeed : public IConsole_Command
{
public:
    CCC_WindSeed(pcstr name) : IConsole_Command(name) { bEmptyArgsHandled = true; }
    void Execute(pcstr args) override
    {
        if (args && *args)
        {
            env::wind_settings.seed = float(atof(args)); // a session that has not begun yet starts from it
            if (g_pGamePersistent)
                g_pGamePersistent->Environment().wind.Reseed(env::wind_settings.seed);
            return;
        }
        const env::WindFrame& air = env::frame().wind;
        Msg("* [wind] seed %.1f, time %.1f s%s", air.seed, air.time, env::wind_settings.frozen ? " (frozen)" : "");
    }
    void Info(TInfo& I) override { xr_strcpy(I, "wind_seed [N] - show or pin the wind service seed"); }
};

// env_time_pin h:m[:s] holds the weather clock at that time of day (QA frame parity: the same sky,
// sun and weather blend in every run); -1 or no argument releases it.
class CCC_EnvTimePin : public IConsole_Command
{
public:
    CCC_EnvTimePin(pcstr name) : IConsole_Command(name) { bEmptyArgsHandled = true; }
    void Execute(pcstr args) override
    {
        extern float g_env_time_pin;
        int h = -1, m = 0, s = 0;
        if (args && *args && sscanf(args, "%d:%d:%d", &h, &m, &s) >= 2 && h >= 0 && h < 24)
            g_env_time_pin = float(h * 3600 + m * 60 + s);
        else
            g_env_time_pin = -1.f;
        Msg("* [env] weather clock %s", g_env_time_pin >= 0.f ? "pinned" : "released");
    }
    void Info(TInfo& I) override { xr_strcpy(I, "env_time_pin [h:m[:s]|-1] - hold or release the weather clock"); }
};

// wind_force N pins the weather ceiling (0 = dead calm, 1 = full gale, 1.25 = the storm
// maximum) regardless of the cycle; -1 or no argument releases it. For tuning and QA.
class CCC_WindForce : public IConsole_Command
{
public:
    CCC_WindForce(pcstr name) : IConsole_Command(name) { bEmptyArgsHandled = true; }
    void Execute(pcstr args) override
    {
        env::wind_settings.force = (args && *args) ? clampr(float(atof(args)), -1.f, 1.25f) : -1.f;
        Msg("* [wind] force %s", env::wind_settings.force >= 0.f ? "pinned" : "released");
    }
    void Info(TInfo& I) override { xr_strcpy(I, "wind_force [0..1.25|-1] - pin or release the wind ceiling"); }
};

class CCC_WindFreeze : public IConsole_Command
{
public:
    CCC_WindFreeze(pcstr name) : IConsole_Command(name) { bEmptyArgsHandled = true; }
    void Execute(pcstr args) override
    {
        bool& frozen = env::wind_settings.frozen;
        frozen = (args && *args) ? atoi(args) != 0 : !frozen;
        Msg("* [wind] %s", frozen ? "frozen" : "running");
    }
    void Info(TInfo& I) override { xr_strcpy(I, "wind_freeze [0|1] - hold the wind field still"); }
};
} // namespace
#include "xr_input.h"
#include "CustomHUD.h"

#include "xr_object.h"
#include "xr_object_list.h"
#include "da_loading_presenter.h"

extern xr_vector<xr_token> vid_monitor_token;
extern xr_map<u32, xr_vector<xr_token>> vid_mode_token;

const xr_token vid_bpp_token[] = {{"16", 16}, {"32", 32}, {nullptr, 0}};
const xr_token snd_headphones_token[] = {
    {"headphones_auto", 0}, {"headphones_on", 1}, {"headphones_off", 2}, {nullptr, 0}};
const xr_token snd_dynamic_range_token[] = {
    {"range_auto", 0}, {"range_headphones", 1}, {"range_speakers", 2}, {"range_night", 3}, {nullptr, 0}};
const xr_token gamepad_gyro_tokens[] = {
    {"off", GyroOff}, {"gyro_aiming", GyroAiming}, {"gyro_always", GyroAlways}, {nullptr, 0}};
const xr_token gamepad_glyph_tokens[] = {
    {"glyphs_auto", 0}, {"glyphs_xbox", 1}, {"glyphs_playstation", 2}, {"glyphs_nintendo", 3}, {nullptr, 0}};
const xr_token animation_blend_curve_token[] = {
    {"linear", AnimationBlend::Linear}, {"smooth", AnimationBlend::Smooth}, {nullptr, 0}};

void IConsole_Command::InvalidSyntax()
{
    TInfo I;
    Info(I);
    Msg("~ Invalid syntax in call to '%s'", cName);
    Msg("~ Valid arguments: %s", I);
}

//-----------------------------------------------------------------------

void IConsole_Command::add_to_LRU(shared_str const& arg)
{
    if (arg.size() == 0 || bEmptyArgsHandled)
    {
        return;
    }

    bool dup = (std::find(m_LRU.begin(), m_LRU.end(), arg) != m_LRU.end());
    if (!dup)
    {
        m_LRU.push_back(arg);
        if (m_LRU.size() > LRU_MAX_COUNT)
        {
            m_LRU.erase(m_LRU.begin());
        }
    }
}

void IConsole_Command::add_LRU_to_tips(vecTips& tips)
{
    vecLRU::reverse_iterator it_rb = m_LRU.rbegin();
    vecLRU::reverse_iterator it_re = m_LRU.rend();
    for (; it_rb != it_re; ++it_rb)
    {
        tips.push_back((*it_rb));
    }
}

// =======================================================

class CCC_Quit : public IConsole_Command
{
public:
    CCC_Quit(pcstr N) : IConsole_Command(N) { bEmptyArgsHandled = true; };
    void Execute(pcstr args) override
    {
        Console->Hide();
        Engine.Event.Defer("KERNEL:disconnect");
        Engine.Event.Defer("KERNEL:quit");
    }
};
//-----------------------------------------------------------------------
// The systems of the frame in their order, with the time of each.
class CCC_FrameSchedule : public IConsole_Command
{
public:
    CCC_FrameSchedule(pcstr name) : IConsole_Command(name) { bEmptyArgsHandled = true; }

    void Execute(pcstr) override
    {
        for (const xray::frame::Schedule::Entry& entry : Engine.Frame.entries())
            Msg("- %-11s %-15s %7.3f ms", xray::frame::phase_name(entry.system.phase), entry.system.name, entry.ms);
    }
};

// dar_trace [frames]: what every thread and the card do in the next frames, written among the logs for chrome://tracing
// or Perfetto. The window that shows the same is the editor's Profiler.
class CCC_Trace : public IConsole_Command
{
public:
    CCC_Trace(pcstr name) : IConsole_Command(name) { bEmptyArgsHandled = true; }

    void Execute(pcstr args) override { Engine.Tracer.ask(*args ? u32(std::max(atoi(args), 1)) : 30u); }
    void Info(TInfo& I) override { xr_sprintf(I, "frames, 1 to %u", xray::profile::Tracer::MaxFrames); }
};

// The classes of the scheduler with what their turns took since the last call.
class CCC_Scheduler : public IConsole_Command
{
public:
    CCC_Scheduler(pcstr name) : IConsole_Command(name) { bEmptyArgsHandled = true; }

    void Execute(pcstr) override { Engine.Sheduler.Report(); }
};

class CCC_DbgStrCheck : public IConsole_Command
{
public:
    CCC_DbgStrCheck(pcstr N) : IConsole_Command(N) { bEmptyArgsHandled = true; };
    void Execute(pcstr args) override { g_pStringContainer->verify(); }
};

//-----------------------------------------------------------------------
class CCC_E_Dump : public IConsole_Command
{
public:
    CCC_E_Dump(pcstr N) : IConsole_Command(N) { bEmptyArgsHandled = true; };
    void Execute(pcstr args) override { Engine.Event.Dump(); }
};
class CCC_E_Signal : public IConsole_Command
{
public:
    CCC_E_Signal(pcstr N) : IConsole_Command(N){};
    void Execute(pcstr args) override
    {
        char Event[128], Param[128];
        Event[0] = 0;
        Param[0] = 0;
        sscanf(args, "%[^,],%s", Event, Param);
        Engine.Event.Signal(Event, (u64)Param);
    }
};

//-----------------------------------------------------------------------
class CCC_Help : public IConsole_Command
{
public:
    CCC_Help(pcstr N) : IConsole_Command(N) { bEmptyArgsHandled = true; };
    void Execute(pcstr args) override
    {
        Log("- --- Command listing: start ---");
        for (const auto [name, command] : Console->Commands)
        {
            IConsole_Command& C = *command;
            TStatus status;
            C.GetStatus(status);
            TInfo info;
            C.Info(info);

            Msg("%-20s (%-10s) --- %s", C.Name(), status, info);
        }
        Log("Key: Ctrl + A         === Select all ");
        Log("Key: Ctrl + C         === Copy to clipboard ");
        Log("Key: Ctrl + V         === Paste from clipboard ");
        Log("Key: Ctrl + X         === Cut to clipboard ");
        Log("Key: Ctrl + Z         === Undo ");
        Log("Key: Ctrl + Insert    === Copy to clipboard ");
        Log("Key: Shift + Insert   === Paste from clipboard ");
        Log("Key: Shift + Delete   === Cut to clipboard ");
        Log("Key: Insert           === Toggle mode <Insert> ");
        Log("Key: Back / Delete          === Delete symbol left / right ");

        Log("Key: Up   / Down            === Prev / Next command in tips list ");
        Log("Key: Ctrl + Up / Ctrl + Down === Prev / Next executing command ");
        Log("Key: Left, Right, Home, End {+Shift/+Ctrl}       === Navigation in text ");
        Log("Key: PageUp / PageDown      === Scrolling history ");
        Log("Key: Tab  / Shift + Tab     === Next / Prev possible command from list");
        Log("Key: Enter  / NumEnter      === Execute current command ");

        Log("- --- Command listing: end ----");
    }
};

//-----------------------------------------------------------------------
class CCC_SaveCFG : public IConsole_Command
{
public:
    CCC_SaveCFG(pcstr N) : IConsole_Command(N) { bEmptyArgsHandled = true; };
    void Execute(pcstr args) override
    {
        string_path cfg_full_name;
        xr_strcpy(cfg_full_name, (xr_strlen(args) > 0) ? args : Console->ConfigFile);

        bool b_abs_name = xr_strlen(cfg_full_name) > 2 && cfg_full_name[1] == ':';

        if (!b_abs_name)
            FS.update_path(cfg_full_name, "$app_data_root$", cfg_full_name);

        if (strext(cfg_full_name))
            *strext(cfg_full_name) = 0;
        xr_strcat(cfg_full_name, ".ltx");

        CMemoryWriter text;
        SettingsFile::begin(text);
        for (const auto [name, command] : Console->Commands)
            command->Save(&text);
        SettingsFile::end(text);
        if (SettingsFile::save(cfg_full_name, text))
            Msg("Config-file [%s] saved successfully", cfg_full_name);
    }
};
CCC_LoadCFG::CCC_LoadCFG(pcstr N) : IConsole_Command(N){};

static u32 s_loadingConfigs = 0;
bool CCC_LoadCFG::Loading() { return s_loadingConfigs != 0; }

void CCC_LoadCFG::Execute(pcstr args)
{
    Msg("Executing config-script \"%s\"...", args);
    string_path cfg_name;

    xr_strcpy(cfg_name, args);
    if (strext(cfg_name))
        *strext(cfg_name) = 0;
    xr_strcat(cfg_name, ".ltx");

    string_path cfg_full_name;

    FS.update_path(cfg_full_name, "$app_data_root$", cfg_name);

    IReader* F = SettingsFile::open(cfg_full_name);
    if (!F)
    {
        FS.update_path(cfg_full_name, "$fs_root$", cfg_name);
        if (!FS.exist(cfg_full_name))
            xr_strcpy(cfg_full_name, cfg_name);
        F = FS.r_open(cfg_full_name);
    }

    string1024 str;
    if (F)
    {
        ++s_loadingConfigs;
        while (!F->eof())
        {
            F->r_string(str, sizeof(str));
            if (str[0] != ';' && allow(str))
                Console->Execute(str);
        }
        --s_loadingConfigs;
        FS.r_close(F);
        Msg("[%s] successfully loaded.", cfg_full_name);
    }
    else
    {
        Msg("! Cannot open script file [%s]", cfg_full_name);
    }
}

CCC_LoadCFG_custom::CCC_LoadCFG_custom(pcstr cmd) : CCC_LoadCFG(cmd) { xr_strcpy(m_cmd, cmd); };
bool CCC_LoadCFG_custom::allow(pcstr cmd) { return (cmd == strstr(cmd, m_cmd)); };
//-----------------------------------------------------------------------
class CCC_Start : public IConsole_Command
{
    void parse(pstr dest, pcstr args, pcstr name)
    {
        dest[0] = 0;
        if (strstr(args, name))
            sscanf(strstr(args, name) + xr_strlen(name), "(%[^)])", dest);
    }

public:
    CCC_Start(pcstr N) : IConsole_Command(N) { bLowerCaseArgs = false; };
    void Execute(pcstr args) override
    {
        string4096 op_server, op_client;
        parse(op_server, args, "server");
        parse(op_client, args, "client");
        xr_strlwr(op_server);

        if (!strstr(op_server, "single"))
        {
            Msg("! Can't start: the game is single-player. Arguments: '%s'.", args);
            return;
        }
        if (!op_client[0])
            xr_strcpy(op_client, "localhost");

        if (g_pGameLevel)
            Engine.Event.Defer("KERNEL:disconnect");
        Engine.Event.Defer("KERNEL:start", u64(xr_strdup(op_server)), u64(xr_strdup(op_client)));
    }
};

class CCC_Disconnect : public IConsole_Command
{
public:
    CCC_Disconnect(pcstr N) : IConsole_Command(N) { bEmptyArgsHandled = true; };
    void Execute(pcstr args) override { Engine.Event.Defer("KERNEL:disconnect"); }
};
//-----------------------------------------------------------------------
class CCC_VID_Reset : public IConsole_Command
{
public:
    CCC_VID_Reset(pcstr N) : IConsole_Command(N) { bEmptyArgsHandled = true; };
    void Execute(pcstr args) override
    {
        if (!Device.b_is_Ready)
            return;

        // The game's own script (xr_actor) asks for this at every load. The targets are made again under a loading
        // screen only when a setting has changed since they were made.
        const xr_string changed = Device.ChangedPictureSettings();
        if (changed.empty() && load_screen_renderer.IsActive())
            return;

        Device.Reset(changed.empty() ? cName : (xr_string(cName) + ", changed: " + changed).c_str());
    }
};
//-----------------------------------------------------------------------
class CCC_VidMonitor : public CCC_Token
{
public:
    CCC_VidMonitor(pcstr name) : CCC_Token(name, &psDeviceMode.Monitor, nullptr) {}

    void Execute(pcstr args) override
    {
        int monitor = -1;
        if (sscanf(args, "%d", &monitor) == 1 && monitor >= 0 && static_cast<u32>(monitor) < CRenderDevice::MonitorCount())
        {
            psDeviceMode.Monitor = static_cast<u32>(monitor);
            return;
        }

        Msg("! Wrong video monitor [%s]", args);
    }

    const xr_token* GetToken() noexcept override
    {
        Device.FillVideoModes();
        return vid_monitor_token.data();
    }
};
//-----------------------------------------------------------------------
class CCC_VidMode : public CCC_Token
{
    u32 _dummy = 0;

public:
    CCC_VidMode(pcstr name) : CCC_Token(name, &_dummy, nullptr) {}

    void Execute(pcstr args) override
    {
        u32 w, h, r = 0;
        const int cnt = sscanf(args, "%ux%u (%uHz)", &w, &h, &r);
        if (cnt >= 2)
        {
            psDeviceMode.Width = w;
            psDeviceMode.Height = h;

            if (cnt == 3)
                psDeviceMode.RefreshRate = r;
        }
        else
        {
            Msg("! Wrong video mode [%s]", args);
        }
    }

    const xr_token* GetToken() noexcept override
    {
        Device.FillVideoModes();
        return vid_mode_token[psDeviceMode.Monitor].data();
    }

    void GetStatus(TStatus& S) override
    {
        xr_sprintf(S, "%ux%u (%uHz)", psDeviceMode.Width, psDeviceMode.Height, psDeviceMode.RefreshRate);
    }

    void Info(TInfo& I) override
    {
        xr_strcpy(I, sizeof(I), "change screen resolution WxH (RHz)");
    }

    void fill_tips(vecTips& tips, u32 /*mode*/) override
    {
        TStatus buf;
        xr_sprintf(buf, "%ux%u (%dHz) (current)", psDeviceMode.Width, psDeviceMode.Height, psDeviceMode.RefreshRate);
        tips.push_back(buf);

        const xr_token* tok = GetToken();
        while (tok->name)
        {
            tips.push_back(tok->name);
            tok++;
        }
    }
};
//-----------------------------------------------------------------------
class CCC_VidWindowMode final : public CCC_Token
{
    inline static xr_token vid_window_mode_token[] =
    {
        { "st_opt_windowed",                rsWindowed             },
        { "st_opt_fullscreen_borderless",   rsFullscreenBorderless },
        { "st_opt_fullscreen",              rsFullscreen           },
        { nullptr,                          -1                     },
    };

public:
    CCC_VidWindowMode(pcstr name) : CCC_Token(name, &psDeviceMode.WindowStyle, vid_window_mode_token) {}

    void Execute(pcstr args) override
    {
        CCC_Token::Execute(args);
        m_fullscreen.set(fl_fullscreen, psDeviceMode.WindowStyle == rsFullscreen);
    }

private:
    enum { fl_fullscreen = 1u << 0u };
    inline static Flags32 m_fullscreen; // for rs_fullscreen backwards compatibility

public:
    class CCC_Fullscreen final : public CCC_Mask
    {
    public:
        CCC_Fullscreen(pcstr name) : CCC_Mask(name, &m_fullscreen, fl_fullscreen)
        {
            m_fullscreen.set(fl_fullscreen, psDeviceMode.WindowStyle == rsFullscreen);
        }

        void Execute(pcstr args) override
        {
            CCC_Mask::Execute(args);
            if (GetValue())
                psDeviceMode.WindowStyle = rsFullscreen;
            else
                psDeviceMode.WindowStyle = rsWindowed;
        }
    };
};
using CCC_Fullscreen = CCC_VidWindowMode::CCC_Fullscreen;
//-----------------------------------------------------------------------
// What held up the frames (xrCore/Hitches.h).
class CCC_Hitches final : public IConsole_Command
{
public:
    CCC_Hitches(pcstr N) : IConsole_Command(N) { bEmptyArgsHandled = true; }
    void Execute(pcstr args) override
    {
        if (!args || !*args)
            Hitches::report();
        else if (!xr_stricmp(args, "reset"))
            Hitches::reset();
        else
            InvalidSyntax();
    }
    void Info(TInfo& I) override { xr_strcpy(I, "nothing: the sums and the last slow frames into the log; or reset"); }
};

//-----------------------------------------------------------------------
class CCC_SND_Restart : public IConsole_Command
{
public:
    CCC_SND_Restart(pcstr N) : IConsole_Command(N) { bEmptyArgsHandled = true; };
    void Execute(pcstr args) override
    {
        GEnv.Sound->_restart();
    }
};

//-----------------------------------------------------------------------
// Rain look. The old sizes were hardcoded 2007 numbers for 800x600: a drop FIVE METRES
// long and thirty centimetres wide - streaks across the screen, not drops. Proper length
// follows exposure: a drop covers 0.7-1.3 m in a 60 fps frame at 40-80 m/s.
// (Read by the renderer's sheet, da_rain_sheet.cpp.)
float ps_r__rain_len = 2.0f;
float ps_r__rain_width = 0.20f; // 0.08 does not read on screen
// Drop colour multiplier: weather configs paint drops dark grey-brown; real rain catches
// skylight and reads lighter than the background. Splashes get their own dimmer value -
// shared colour turned them into white grit ("hail") on dark ground.
float ps_r__rain_bright = 2.2f;
float ps_r__rain_splash_bright = 0.9f;
// Drops in the air around the player and their radius. Thinner drops need more of them.
// A drop costs the graphics card a few reads of the rain's map of the sky (da_rain_sheet.cs).
int ps_r__rain_drops = 6000;
float ps_r__rain_radius = 14.0f;
// Ground splash share per landed drop and splash life.
float ps_r__rain_splash = 1.0f;
// Crown lifetime. The sheet clamps this into the physical crown envelope [0.06, 0.18] s, so the
// registered range below is that envelope and nothing wider: a real crown peaks at 3 ms and is
// gone by 100 ms, and the old 0.30 default sat at the top of the envelope pretending to be a
// third of a second.
float ps_r__rain_splash_time = 0.10f;

// QA diagnostic: log one average-FPS line every N seconds (0 = off). See device.cpp.
int ps_r__fps_log = 0;
// Spent cartridge cases lying about at once (xrGame da_shells); the quality preset sets it.
int ps_shells_max = 128;
// Pieces of broken things, the same (xrGame, debris.h).
int ps_debris_max = 160;

// Exported: the renderer's final combine applies the curve.
float ps_gamma = 1.f, ps_brightness = 1.f, ps_contrast = 1.f;

//-----------------------------------------------------------------------

// The renderer, Vulkan: the game's one. The engine sets it once at the start; a "renderer" line of an older user.ltx or a
// script asking for another changes nothing, and it is not saved. Id 8: old scripts compare the renderer's id, and every
// id from 4 up takes their paths for the full renderer.
const xr_token renderer_token[] = {{"renderer_r6", 8}, {nullptr, -1}};
class CCC_renderer final : public CCC_Token
{
    u32 renderer_value = 0;

public:
    CCC_renderer(pcstr N) : CCC_Token(N, &renderer_value, renderer_token) {}

    void Execute(pcstr args) override
    {
        if (renderer_value)
            return;
        CCC_Token::Execute(args);
        CrashReporter::SetRenderer(args);
    }

    void Save(IWriter*) override {}
};

class CCC_soundDevice : public CCC_Token
{
    using inherited = CCC_Token;

public:
    CCC_soundDevice(pcstr N) : inherited(N, &snd_device_id, nullptr){};
    ~CCC_soundDevice() override {}
    void Execute(pcstr args) override
    {
        if (!Engine.Sound.ChooseDevice(args))
            InvalidSyntax();
    }

    const xr_token* GetToken() noexcept override
    {
        tokens = Engine.Sound.GetDevicesList().data();
        return tokens;
    }

    // A device that is away for this run of the game stays the chosen one.
    void Save(IWriter* F) override
    {
        if (pcstr awaited = Engine.Sound.GetAwaitedDevice(); *awaited)
            F->w_printf("%s %s\r\n", cName, awaited);
        else
            inherited::Save(F);
    }
};

// A command of older configurations that has nothing left to set: it is taken and changes nothing.
class CCC_Retired final : public IConsole_Command
{
public:
    CCC_Retired(pcstr name) : IConsole_Command(name) { bEmptyArgsHandled = true; }
    void Execute(pcstr) override {}
    void Info(TInfo& I) override { xr_strcpy(I, "has no effect"); }
    void Save(IWriter*) override {}
};

//-----------------------------------------------------------------------

class CCC_ExclusiveMode : public IConsole_Command
{
private:
    using inherited = IConsole_Command;

public:
    CCC_ExclusiveMode(pcstr N) : inherited(N) {}
    void Execute(pcstr args) override
    {
        bool value = false;
        if (!xr_strcmp(args, "on"))
            value = true;
        else if (!xr_strcmp(args, "off"))
            value = false;
        else if (!xr_strcmp(args, "true"))
            value = true;
        else if (!xr_strcmp(args, "false"))
            value = false;
        else if (!xr_strcmp(args, "1"))
            value = true;
        else if (!xr_strcmp(args, "0"))
            value = false;
        else
            InvalidSyntax();

        pInput->ExclusiveMode(value);
    }

    void Save(IWriter* F) override {}
};

class CCC_HideConsole : public IConsole_Command
{
public:
    CCC_HideConsole(pcstr N) : IConsole_Command(N) { bEmptyArgsHandled = true; }
    void Execute(pcstr args) override { Console->Hide(); }
    void GetStatus(TStatus& S) override { S[0] = 0; }
    void Info(TInfo& I) override { xr_sprintf(I, sizeof(I), "hide console"); }
};

class CCC_Editor : public IConsole_Command
{
public:
    CCC_Editor(pcstr name) : IConsole_Command(name) { bEmptyArgsHandled = true; }
    void Execute(pcstr args) override
    {
        Device.editor().SetState(xray::editor::ide::visible_state::full);
    }
};

float g_fov = 67.5f;
float psHUD_FOV = 0.375f;
float psHUD_FOV_def = 0.375f;
int g_pause_in_background = 0;

extern int rsDVB_Size;
extern int rsDIB_Size;

extern Flags32 psEnvFlags;

extern int g_ErrorLineCount;

int ps_r__Supersample = 1;
int ps_r__WallmarksOnSkeleton = 0;
// Colour correction sliders (Options -> Video). 0.5 on every channel is a neutral white
// balance: whites stay white and the scene takes its colour from the light and the sky. The
// 0.42 / 0.50 / 0.65 the x86 build shipped was Dead Air's cold cast; a real camera shows none.
float ps_r__color_base_r = 0.5f;
float ps_r__color_base_g = 0.5f;
float ps_r__color_base_b = 0.5f;
float ps_r__color_add_r = 0.f;
float ps_r__color_add_g = 0.f;
float ps_r__color_add_b = 0.f;
// Extra motion files mixed into the PLAYER HANDS model on load. The 3D PDA hand set ships as
// its own .omf, while the DA hands models enumerate their weapon omfs explicitly (no wildcard
// ref) - so the render-side loader appends this list, but only to a model asked for as the hands
// (ModelUse::Hands). The list itself is data-driven: player_hud fills it from
// dead_air_x64_pda3d.ltx before the first hands are asked for, and it stays so.
xr_vector<shared_str> g_player_hud_extra_omf;
// Per-rig-family overrides: when the hands model path contains `first`, the extra list is
// replaced by the matching `second` files (exo rigs carry a different bind pose, so the
// same animations exist retargeted per family). Data-driven from [player_hud_extra_omf_variants].
xr_vector<std::pair<shared_str, shared_str>> g_player_hud_extra_omf_variants;
// Per hands model: `model file stem = omf path or dir\*.omf glob`, appended IN ADDITION to the
// lists above. Data-driven from [da_hud_animations] in system.ltx (the animation module).
xr_vector<std::pair<shared_str, shared_str>> g_player_hud_extra_omf_by_model;
// 3D PDA screen state, published by the game each frame and bound to the pda screen shader:
// affects = (interference level, phase driver, brightness, boot flag) - the m_affects
// contract of the Gunslinger original; rect = the PDA face sub-rect inside $user$ui in UV
// (so the screen UVs are data, not geometry, and any pda*.xml layout keeps working).
Fvector4 g_pda_screen_affects = {0.f, 0.f, 1.f, 0.f};
Fvector4 g_pda_screen_rect = {0.f, 0.f, 1.f, 1.f};
// The first-person hud drawn mirrored on x (the left-handed mode): -1, else 1. Set once a frame by
// player_hud::update; renderers and gameplay read it instead of the console flag.
float g_hud_mirror = 1.f;
// Screen-space bbox (uv min.xy, max.xy) of the held 3D PDA for the TAA exclusion: the
// device screen is a forward pass with no depth in the G-buffer, so reprojection under it
// follows the BACKGROUND and smears the display. Empty when min > max.
Fvector4 g_pda_taa_bbox = {1.f, 1.f, 0.f, 0.f};
// How many of the eight wave rows the water shader is allowed to evaluate. Rides the quality
// preset (xrRender_console.cpp) and is read back by the water service (env/Water.cpp), so it
// has to live where both the render DLL and the engine can reach it.
int ps_r__water_waves = 8;
// The rest of the water ladder. All of these are read on BOTH sides of the DLL boundary - the
// render targets and the shaders on one, the field solver and the rain service on the other -
// so they live here with the wave count rather than in xrRender_console.cpp.
// Ripple field resolution in texels; 0 means the field is not created at all and the surface
// falls back to the eight analytic ring slots. Read at renderer create.
int ps_r__water_ripple = 512;
int ps_r__visor_drops = 512;
int ps_r__visor_drops_active = 0;
// What the renderer ACTUALLY created, published back by r2_rendertarget once the pair exists
// (0 when there is none). The wish above changes live on every preset sync while the targets
// are sized once, so the sea-state solver and the sim pass must read this and not the wish -
// otherwise the Laplacian taps land at half a texel and the field stops propagating.
int ps_r__water_ripple_active = 0;
// What the camera under a water surface gets: 1 tint, 2 +fog, 3 +warp, 4 full.
int ps_r__water_underwater = 3;
// Sun caustics under the water field, as a modulation of the sun term in the accum passes.
int ps_r__water_caustics = 0;
// 1 = puddles are placed from the rain occlusion pass's fill map instead of value noise.
int ps_r__puddle_fill = 1;
// Rain ladder: the drops' count, 3 +streak lighting, 4 +rain into the ripple field.
int ps_r__rain_quality = 2;

extern int ps_fps_limit;

class CCC_VidFpsLimit final : public CCC_Token
{
    inline static u32 selectedValue = 0;
    inline static xr_token fpsLimitTokens[] =
    {
        { "st_opt_fps_unlimited", 0 },
        { "30", 30 },
        { "60", 60 },
        { "75", 75 },
        { "90", 90 },
        { "120", 120 },
        { "144", 144 },
        { "165", 165 },
        { "240", 240 },
        { nullptr, 0 },
    };

    // The console variable rs_fps_limit accepts any value; the menu only offers the presets
    // above, so anything else is shown as "unlimited" until the player picks from the list.
    static void SynchronizeValue()
    {
        selectedValue = 0;
        for (const xr_token* token = fpsLimitTokens; token->name; ++token)
        {
            if (token->id == ps_fps_limit)
            {
                selectedValue = token->id;
                break;
            }
        }
    }

public:
    explicit CCC_VidFpsLimit(pcstr name) : CCC_Token(name, &selectedValue, fpsLimitTokens) {}

    void Execute(pcstr args) override
    {
        SynchronizeValue(); // a failed token lookup then writes back the current limit

        // "off" and "st_opt_off" are how older configs and the retired vid_fps_lock alias
        // spelled the unlimited state.
        if (!xr_stricmp(args, "st_opt_off") || !xr_stricmp(args, "off") || !xr_strcmp(args, "0"))
            selectedValue = 0;
        else
            CCC_Token::Execute(args); // reports unknown tokens itself and keeps the old value

        ps_fps_limit = static_cast<int>(selectedValue);
    }

    void GetStatus(TStatus& status) override
    {
        SynchronizeValue();
        CCC_Token::GetStatus(status);
    }

    void fill_tips(vecTips& tips, u32 mode) override
    {
        SynchronizeValue();
        CCC_Token::fill_tips(tips, mode);
    }

    // rs_fps_limit is the persisted variable; saving this alias too would fight with it.
    void Save(IWriter*) override {}
};

class CCC_VSync final : public CCC_Token
{
    inline static xr_token tokens[] =
    {
        { "st_vsync_off", VSyncOff },
        { "st_vsync_on", VSyncOn },
        { "st_vsync_adaptive", VSyncAdaptive },
        { nullptr, 0 },
    };

public:
    explicit CCC_VSync(pcstr name) : CCC_Token(name, &psVSyncMode, tokens) {}

    void Execute(pcstr args) override
    {
        CCC_Token::Execute(args);
        psDeviceFlags.set(rsVSync, psVSyncMode != VSyncOff);
    }
};

// rs_v_sync: the on/off switch of older configs and of the original video page. Never saved: rs_vsync is.
class CCC_VSyncSwitch final : public CCC_Mask
{
public:
    explicit CCC_VSyncSwitch(pcstr name) : CCC_Mask(name, &psDeviceFlags, rsVSync) {}

    void Execute(pcstr args) override
    {
        CCC_Mask::Execute(args);
        if (!psDeviceFlags.test(rsVSync))
            psVSyncMode = VSyncOff;
        else if (psVSyncMode == VSyncOff)
            psVSyncMode = VSyncOn;
    }

    void Save(IWriter*) override {}
};

// Session overrides, the engine-side twins of xrRender_console.cpp's pair: the value is
// never written to user.ltx, so the authored default (or the preset) is the single source
// of truth and a knob tweaked mid-session dies with the session.
class CCC_RuntimeInteger final : public CCC_Integer
{
public:
    CCC_RuntimeInteger(pcstr name, int* target, int minimum, int maximum)
        : CCC_Integer(name, target, minimum, maximum)
    {
    }

    void Save(IWriter*) override {}
};

class CCC_RuntimeFloat final : public CCC_Float
{
public:
    CCC_RuntimeFloat(pcstr name, float* target, float minimum, float maximum)
        : CCC_Float(name, target, minimum, maximum)
    {
    }

    void Save(IWriter*) override {}
};

void CCC_Register()
{
    // General
    CMD1(CCC_Help, "help");
    CMD1(CCC_Quit, "quit");
    CMD1(CCC_Start, "start");
    CMD1(CCC_Disconnect, "disconnect");
    CMD1(CCC_SaveCFG, "cfg_save");
    CMD1(CCC_LoadCFG, "cfg_load");
    CMD4(CCC_Float, "animation_blend_min_time", &AnimationBlend::g_min_time, 0.f, 10.f);
    CMD4(CCC_Integer, "r__shells", &ps_shells_max, 0, 1024);
    CMD4(CCC_Integer, "r__debris", &ps_debris_max, 0, 1024);
    // The hang watchdog (da_watchdog.h): a report and the main thread's stack after 15 s without a frame.
    CMD4(CCC_Integer, "dar_watchdog", &g_dar_watchdog, 0, 1);
    // A frame in play that takes longer is told in the log with what it did; 0 tells none.
    CMD4(CCC_Integer, "dar_hitch_ms", &Hitches::slower_than_ms, 0, 1000);
    CMD1(CCC_Hitches, "dar_hitches");
    CMD1(CCC_FrameSchedule, "dar_frame_schedule");
    CMD1(CCC_Trace, "dar_trace");
    CMD1(CCC_Scheduler, "dar_scheduler");
    CMD3(CCC_Token, "animation_blend_curve", &AnimationBlend::g_curve, animation_blend_curve_token);

#ifdef DEBUG
    CMD1(CCC_DbgStrCheck, "dbg_str_check");

    // Events
    CMD1(CCC_E_Dump, "e_list");
    CMD1(CCC_E_Signal, "e_signal");

    CMD3(CCC_Mask, "rs_clear_bb", &psDeviceFlags, rsClearBB);

#endif // DEBUG

    CMD3(CCC_Mask, "rs_detail", &psDeviceFlags, rsDrawDetails);
    CMD3(CCC_Mask, "rs_render_statics", &psDeviceFlags, rsDrawStatic);
    CMD3(CCC_Mask, "rs_render_dynamics", &psDeviceFlags, rsDrawDynamic);
    CMD3(CCC_Mask, "rs_render_particles", &psDeviceFlags, rsDrawParticles);
    CMD3(CCC_Mask, "rs_wireframe", &psDeviceFlags, rsWireframe);

    // Render device states
    CMD4(CCC_Integer, "r__supersample", &ps_r__Supersample, 1, 4);
    CMD4(CCC_Integer, "r__wallmarks_on_skeleton", &ps_r__WallmarksOnSkeleton, 0, 1);
    CMD4(CCC_Float, "r__color_base_r", &ps_r__color_base_r, 0.3f, 0.8f);
    CMD4(CCC_Float, "r__color_base_g", &ps_r__color_base_g, 0.3f, 0.8f);
    CMD4(CCC_Float, "r__color_base_b", &ps_r__color_base_b, 0.3f, 0.8f);
    CMD4(CCC_Float, "r__color_add_r", &ps_r__color_add_r, -0.5f, 0.5f);
    CMD4(CCC_Float, "r__color_add_g", &ps_r__color_add_g, -0.5f, 0.5f);
    CMD4(CCC_Float, "r__color_add_b", &ps_r__color_add_b, -0.5f, 0.5f);
    // r__season and its QA commands (da_season.cpp).
    da_season_register_commands();
    // r__season_weather, r__season_daylight and the climate's QA commands (da_climate.cpp).
    da_climate_register_console();

    CMD1(CCC_Editor, "rs_editor");

    CMD4(CCC_Integer, "rs_fps_limit", &ps_fps_limit, 0, 501); // 0 = unlimited
    CMD4(CCC_Integer, "g_pause_in_background", &g_pause_in_background, 0, 1);
    // the loading screen drawn by a presenter of its own, a thread, a device and a window (da_loading_presenter.h)
    CMD4(CCC_Integer, "loading_screen_async", &psLoadingScreenAsync, 0, 1);
    CMD4(CCC_Integer, "loading_screen_capture", &psLoadingScreenCapture, 0, 400);
    CMD1(CCC_VidFpsLimit, "vid_fps_limit");
    CMD3(CCC_Mask, "rs_always_active", &psDeviceFlags, rsAlwaysActive);
    CMD1(CCC_VSync, "rs_vsync");
    CMD1(CCC_VSyncSwitch, "rs_v_sync");
    CMD1(CCC_Fullscreen, "rs_fullscreen");
    CMD3(CCC_Mask, "rs_stats", &psDeviceFlags, rsStatistic);
    CMD3(CCC_Mask, "rs_fps", &psDeviceFlags, rsShowFPS);
    CMD3(CCC_Mask, "rs_fps_graph", &psDeviceFlags, rsShowFPSGraph);
    CMD4(CCC_Float, "rs_vis_distance", &psVisDistance, 0.4f, 1.5f);

    CMD3(CCC_Mask, "rs_cam_pos", &psDeviceFlags, rsCameraPos);
#ifdef DEBUG
    CMD3(CCC_Mask, "rs_occ_draw", &psDeviceFlags, rsOcclusionDraw);
#endif // DEBUG

    CMD4(CCC_Float, "rs_c_gamma", &ps_gamma, 0.5f, 1.5f);
    CMD4(CCC_Float, "rs_c_brightness", &ps_brightness, 0.5f, 1.5f);
    CMD4(CCC_Float, "rs_c_contrast", &ps_contrast, 0.5f, 1.5f);
    // The rain knobs are session overrides, not user.ltx lines. What rain LOOKS like (streak
    // size, brightness, splash share and lifetime, the drop volume's radius) is a look constant
    // re-applied by the preset sync, and the one genuine quality column - the drop budget -
    // rides the ladder once, downstream: da_rain_sheet.cpp scales this base by the r__rain_quality
    // tier. A pinned line here defeated both, and stale ones are out there (r__rain_splash_time
    // 0.3 ships in appdata\user.ltx).
    CMD4(CCC_RuntimeFloat, "r__rain_len", &ps_r__rain_len, 0.2f, 8.f);
    CMD4(CCC_RuntimeFloat, "r__rain_width", &ps_r__rain_width, 0.02f, 0.5f);
    CMD4(CCC_RuntimeFloat, "r__rain_bright", &ps_r__rain_bright, 0.5f, 6.f);
    CMD4(CCC_RuntimeFloat, "r__rain_splash_bright", &ps_r__rain_splash_bright, 0.1f, 4.f);
    CMD4(CCC_RuntimeInteger, "r__rain_drops", &ps_r__rain_drops, 500, 20000);
    CMD4(CCC_RuntimeFloat, "r__rain_radius", &ps_r__rain_radius, 5.f, 40.f);
    CMD4(CCC_RuntimeFloat, "r__rain_splash", &ps_r__rain_splash, 0.f, 1.f);
    // Range = the crown envelope Rain.cpp clamps to, so no value in it is a no-op.
    CMD4(CCC_RuntimeFloat, "r__rain_splash_time", &ps_r__rain_splash_time, 0.06f, 0.20f);
    CMD4(CCC_Integer, "r__fps_log", &ps_r__fps_log, 0, 60);
    {
        // 1 = log the live service numbers; 2 = also self-spawn a test blast ring ahead of
        // the camera every 5 s (verifies the ring chain without throwing grenades).
        CMD4(CCC_Integer, "wind_dbg", &ps_e_wind_dbg, 0, 3);
        // wind_seed N re-seeds the service and restarts its clock (the same N replays the
        // same wind - benchmarks, screenshot comparisons); wind_freeze 1 holds the field.
        CMD1(CCC_WindSeed, "wind_seed");
        CMD1(CCC_WeatherList, "weather_list");
        CMD1(CCC_WindFreeze, "wind_freeze");
        CMD1(CCC_WindForce, "wind_force");
        CMD1(CCC_EnvTimePin, "env_time_pin");
    }

    // Texture manager
    CMD4(CCC_Integer, "texture_lod", &psTextureLOD, 0, 4);

    // General video control
    CMD1(CCC_VidMonitor, "vid_monitor");
    CMD1(CCC_VidMode, "vid_mode");
    CMD1(CCC_VidWindowMode, "vid_window_mode");

#ifdef DEBUG
    CMD3(CCC_Token, "vid_bpp", &psDeviceMode.BitsPerPixel, vid_bpp_token);
#endif // DEBUG

    CMD1(CCC_VID_Reset, "vid_restart");

    // Sound
    CMD2(CCC_Float, "snd_volume_eff", &psSoundVEffects);
    CMD2(CCC_Float, "snd_volume_music", &psSoundVMusic);
    CMD2(CCC_Float, "snd_volume_voices", &psSoundVVoices);
    CMD2(CCC_Float, "snd_volume_ambience", &psSoundVAmbience);
    CMD2(CCC_Float, "snd_volume_interface", &psSoundVInterface);
    CMD2(CCC_Float, "snd_volume_radio", &psSoundVRadio);
    CMD1(CCC_SND_Restart, "snd_restart");
    CMD3(CCC_Token, "snd_headphones", &psSoundHeadphones, snd_headphones_token);
    CMD3(CCC_Token, "snd_dynamic_range", &psSoundRange, snd_dynamic_range_token);
    CMD3(CCC_Mask, "snd_efx", &psSoundFlags, ss_EFX);
    CMD4(CCC_RuntimeInteger, "snd_geom_reverb", &psSoundGeomReverb, 0, 2);
    CMD4(CCC_RuntimeFloat, "snd_occlusion_hf", &psSoundOcclusionHF, 0.f, 6000.f);
    CMD4(CCC_Integer, "snd_targets", &psSoundTargets, 4, 256);
    CMD4(CCC_Integer, "snd_cache_size", &psSoundCacheSizeMB, 64, 512);
    CMD1(CCC_Retired, "snd_acceleration");
    CMD1(CCC_Retired, "snd_use_float32");
    CMD1(CCC_Retired, "snd_precache_all");
    // the streamer mode: nothing copyrighted plays (xrSound's SoundRender_Rights.cpp)
    CMD4(CCC_Integer, "snd_streamer_mode", &psSoundStreamerMode, 0, 1);

#ifdef DEBUG
    CMD3(CCC_Mask, "snd_stats", &g_stats_flags, st_sound);
    CMD3(CCC_Mask, "snd_stats_min_dist", &g_stats_flags, st_sound_min_dist);
    CMD3(CCC_Mask, "snd_stats_max_dist", &g_stats_flags, st_sound_max_dist);
    CMD3(CCC_Mask, "snd_stats_ai_dist", &g_stats_flags, st_sound_ai_dist);
    CMD3(CCC_Mask, "snd_stats_info_name", &g_stats_flags, st_sound_info_name);
    CMD3(CCC_Mask, "snd_stats_info_object", &g_stats_flags, st_sound_info_object);

    CMD4(CCC_Integer, "error_line_count", &g_ErrorLineCount, 6, 1024);
#endif // DEBUG

    // Mouse
    CMD3(CCC_Mask, "mouse_invert", &psMouseInvert, 1);
    psMouseSens = 0.12f;
    CMD4(CCC_Float, "mouse_sens", &psMouseSens, 0.001f, 0.6f);
    CMD4(CCC_Float, "ui_cursor_sens", &psUICursorSens, 0.1f, 10.f);

    // Gamepad
    CMD3(CCC_Mask, "gamepad_invert_x", &psGamepadFlags, GamepadInvertX);
    CMD3(CCC_Mask, "gamepad_invert_y", &psGamepadFlags, GamepadInvertY);
    CMD4(CCC_Float, "gamepad_look_x", &psGamepadLookX, 40.f, 500.f);
    CMD4(CCC_Float, "gamepad_look_y", &psGamepadLookY, 40.f, 400.f);
    CMD4(CCC_Float, "gamepad_aim_look", &psGamepadAimLook, 0.2f, 1.5f);
    CMD4(CCC_Float, "gamepad_look_curve", &psGamepadLookCurve, 1.f, 3.f);
    CMD4(CCC_Float, "gamepad_stick_inner_deadzone", &psControllerStickInnerDeadZone, 0.f, 0.5f);
    CMD4(CCC_Float, "gamepad_stick_outer_deadzone", &psControllerStickOuterDeadZone, 0.5f, 1.f);
    CMD3(CCC_Token, "gamepad_gyro", &psGamepadGyro, gamepad_gyro_tokens);
    CMD4(CCC_Float, "gamepad_gyro_sens", &psGamepadGyroSens, 0.2f, 6.f);
    CMD4(CCC_Float, "gamepad_vibration", &psGamepadVibration, 0.f, 1.f);
    CMD3(CCC_Mask, "gamepad_trigger_effects", &psGamepadFlags, GamepadTriggerEffects);
    CMD3(CCC_Mask, "gamepad_light", &psGamepadFlags, GamepadLight);
    CMD3(CCC_Token, "gamepad_glyphs", &psGamepadGlyphs, gamepad_glyph_tokens);
    CMD4(CCC_Float, "gamepad_cursor_autohide_time", &psControllerCursorAutohideTime, 0.5f, 3.f);

    // Camera
    CMD2(CCC_Float, "cam_inert", &psCamInert);
    CMD2(CCC_Float, "cam_slide_inert", &psCamSlideInert);

    CMD1(CCC_renderer, "renderer");

    CMD1(CCC_soundDevice, "snd_device");

    psSoundOcclusionScale = pSettings->r_float("sound", "occlusion_scale");
    clamp(psSoundOcclusionScale, 0.1f, .5f);

    CMD1(CCC_Retired, "net_dbg_dump_export_obj");
    CMD1(CCC_Retired, "net_dbg_dump_import_obj");

#ifdef DEBUG
#endif

    CMD1(CCC_ExclusiveMode, "input_exclusive_mode");
    extern int g_svDedicateServerUpdateReate;
    CMD4(CCC_Integer, "sv_dedicated_server_update_rate", &g_svDedicateServerUpdateReate, 1, 1000);

    CMD1(CCC_HideConsole, "hide");

#ifdef DEBUG
    extern BOOL debug_destroy;
    CMD4(CCC_Integer, "debug_destroy", &debug_destroy, 0, 1);

    extern int g_bShowRedText;
    CMD4(CCC_Integer, "debug_show_red_text", &g_bShowRedText, 0, 1);
#endif

    extern int ps_disable_lens_flare;
    CMD4(CCC_Integer, "disable_lens_flare", &ps_disable_lens_flare, 0, 1);
};
