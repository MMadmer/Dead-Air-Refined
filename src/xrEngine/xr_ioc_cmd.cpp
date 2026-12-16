#include "stdafx.h"
#include "xrCore/Animation/AnimationBlendSettings.hpp"
#include "xrCore/Debug/CrashReport.h"
#include "IGame_Level.h"

#include "XR_IOConsole.h"
#include "da_watchdog.h"
#include "xr_ioc_cmd.h"

#include "CameraManager.h"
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
        const auto& env = g_pGamePersistent->Environment();
        for (const auto& cycle : env.WeatherCycles)
            Msg("* [weather] cycle '%s' (%zu descriptors)", cycle.first.c_str(), cycle.second.size());
        for (const auto& fx : env.WeatherFXs)
            Msg("* [weather] fx '%s'", fx.first.c_str());
    }
};

class CCC_WindSeed : public IConsole_Command
{
public:
    CCC_WindSeed(pcstr name) : IConsole_Command(name) { bEmptyArgsHandled = true; }
    void Execute(pcstr args) override
    {
        extern float g_wind_seed_override;
        if (args && *args)
            g_wind_seed_override = float(atof(args)); // honoured at the first tick if that is still ahead
        if (!g_pGamePersistent)
            return;
        auto& env = g_pGamePersistent->Environment();
        if (!args || !*args)
        {
            Msg("* [wind] seed %.1f, time %.1f s%s", env.eff_wind_seed, env.eff_wind_time,
                env.eff_wind_freeze ? " (frozen)" : "");
            return;
        }
        env.wind_reseed(g_wind_seed_override);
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
        extern float g_wind_force_override;
        const float value = (args && *args) ? clampr(float(atof(args)), -1.f, 1.25f) : -1.f;
        g_wind_force_override = value; // honoured at the first tick if that is still ahead
        if (!g_pGamePersistent)
            return;
        auto& env = g_pGamePersistent->Environment();
        env.eff_wind_force = value;
        Msg("* [wind] force %s", env.eff_wind_force >= 0.f ? "pinned" : "released");
    }
    void Info(TInfo& I) override { xr_strcpy(I, "wind_force [0..1.25|-1] - pin or release the wind ceiling"); }
};

class CCC_WindFreeze : public IConsole_Command
{
public:
    CCC_WindFreeze(pcstr name) : IConsole_Command(name) { bEmptyArgsHandled = true; }
    void Execute(pcstr args) override
    {
        if (!g_pGamePersistent)
            return;
        auto& env = g_pGamePersistent->Environment();
        env.eff_wind_freeze = (args && *args) ? (atoi(args) != 0 ? 1 : 0) : !env.eff_wind_freeze;
        Msg("* [wind] %s", env.eff_wind_freeze ? "frozen" : "running");
    }
    void Info(TInfo& I) override { xr_strcpy(I, "wind_freeze [0|1] - hold the wind field still"); }
};
} // namespace
#include "xr_input.h"
#include "CustomHUD.h"

#include "xr_object.h"
#include "xr_object_list.h"
#include "da_loading_presenter.h"

xr_vector<xr_token> VidQualityToken;

extern xr_vector<xr_token> vid_monitor_token;
extern xr_map<u32, xr_vector<xr_token>> vid_mode_token;

const xr_token vid_bpp_token[] = {{"16", 16}, {"32", 32}, {0, 0}};
const xr_token snd_precache_all_token[] = {{"off", 0}, {"on", 1}, {0, 0}};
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
    virtual void Execute(pcstr args)
    {
        // TerminateProcess(GetCurrentProcess(),0);
        Console->Hide();
        Engine.Event.Defer("KERNEL:disconnect");
        Engine.Event.Defer("KERNEL:quit");
    }
};
//-----------------------------------------------------------------------
class CCC_DbgStrCheck : public IConsole_Command
{
public:
    CCC_DbgStrCheck(pcstr N) : IConsole_Command(N) { bEmptyArgsHandled = true; };
    virtual void Execute(pcstr args) { g_pStringContainer->verify(); }
};

class CCC_DbgStrDump : public IConsole_Command
{
public:
    CCC_DbgStrDump(pcstr N) : IConsole_Command(N) { bEmptyArgsHandled = true; };
    virtual void Execute(pcstr args) { g_pStringContainer->dump(); }
};
//-----------------------------------------------------------------------
class CCC_E_Dump : public IConsole_Command
{
public:
    CCC_E_Dump(pcstr N) : IConsole_Command(N) { bEmptyArgsHandled = true; };
    virtual void Execute(pcstr args) { Engine.Event.Dump(); }
};
class CCC_E_Signal : public IConsole_Command
{
public:
    CCC_E_Signal(pcstr N) : IConsole_Command(N){};
    virtual void Execute(pcstr args)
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
    virtual void Execute(pcstr args)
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

XRCORE_API void _dump_open_files(int mode);
class CCC_DumpOpenFiles : public IConsole_Command
{
public:
    CCC_DumpOpenFiles(pcstr N) : IConsole_Command(N) { bEmptyArgsHandled = false; };
    virtual void Execute(pcstr args)
    {
        int _mode = atoi(args);
        _dump_open_files(_mode);
    }
};

//-----------------------------------------------------------------------
class CCC_SaveCFG : public IConsole_Command
{
public:
    CCC_SaveCFG(pcstr N) : IConsole_Command(N) { bEmptyArgsHandled = true; };
    virtual void Execute(pcstr args)
    {
        string_path cfg_full_name;
        xr_strcpy(cfg_full_name, (xr_strlen(args) > 0) ? args : Console->ConfigFile);

        bool b_abs_name = xr_strlen(cfg_full_name) > 2 && cfg_full_name[1] == ':';

        if (!b_abs_name)
            FS.update_path(cfg_full_name, "$app_data_root$", cfg_full_name);

        if (strext(cfg_full_name))
            *strext(cfg_full_name) = 0;
        xr_strcat(cfg_full_name, ".ltx");

        bool b_allow = true;
#if defined(XR_PLATFORM_WINDOWS)
        if (FS.exist(cfg_full_name))
            b_allow = SetFileAttributes(cfg_full_name, FILE_ATTRIBUTE_NORMAL);
#endif
        if (b_allow)
        {
            IWriter* F = FS.w_open(cfg_full_name);
            for (const auto [name, command] : Console->Commands)
                command->Save(F);
            FS.w_close(F);
            Msg("Config-file [%s] saved successfully", cfg_full_name);
        }
        else
            Msg("! Cannot store config file [%s]", cfg_full_name);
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

    if (!FS.exist(cfg_full_name))
        FS.update_path(cfg_full_name, "$fs_root$", cfg_name);

    if (!FS.exist(cfg_full_name))
        xr_strcpy(cfg_full_name, cfg_name);

    IReader* F = FS.r_open(cfg_full_name);

    string1024 str;
    if (F)
    {
        ++s_loadingConfigs;
        while (!F->eof())
        {
            F->r_string(str, sizeof(str));
            if (allow(str))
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

    void protect_Name_strlwr(pstr str)
    {
        string4096 out;
        xr_strcpy(out, sizeof(out), str);
        xr_strlwr(str);

        pcstr name_str = "name=";
        pcstr name1 = strstr(str, name_str);
        if (!name1 || !xr_strlen(name1))
        {
            return;
        }
        int begin_p = xr_strlen(str) - xr_strlen(name1) + xr_strlen(name_str);
        if (begin_p < 1)
        {
            return;
        }

        pcstr name2 = strchr(name1, '/');
        int end_p = xr_strlen(str) - ((name2) ? xr_strlen(name2) : 0);
        if (begin_p >= end_p)
        {
            return;
        }
        for (int i = begin_p; i < end_p; ++i)
        {
            str[i] = out[i];
        }
    }

public:
    CCC_Start(pcstr N) : IConsole_Command(N) { bLowerCaseArgs = false; };
    virtual void Execute(pcstr args)
    {
        /* if (g_pGameLevel) {
         Log ("! Please disconnect/unload first");
         return;
         }
         */
        string4096 op_server, op_client, op_demo;
        op_server[0] = 0;
        op_client[0] = 0;

        parse(op_server, args, "server"); // 1. server
        parse(op_client, args, "client"); // 2. client
        parse(op_demo, args, "demo"); // 3. demo

        xr_strlwr(op_server);
        protect_Name_strlwr(op_client);

        if (!op_client[0] && strstr(op_server, "single"))
            xr_strcpy(op_client, "localhost");

        if ((0 == xr_strlen(op_client)) && (0 == xr_strlen(op_demo)))
        {
            Log("! Can't start game without client. Arguments: '%s'.", args);
            return;
        }
        if (g_pGameLevel)
            Engine.Event.Defer("KERNEL:disconnect");

        if (xr_strlen(op_demo))
        {
            Engine.Event.Defer("KERNEL:start_mp_demo", u64(xr_strdup(op_demo)), 0);
        }
        else
        {
            Engine.Event.Defer(
                "KERNEL:start", u64(xr_strlen(op_server) ? xr_strdup(op_server) : 0), u64(xr_strdup(op_client)));
        }
    }
};

class CCC_Disconnect : public IConsole_Command
{
public:
    CCC_Disconnect(pcstr N) : IConsole_Command(N) { bEmptyArgsHandled = true; };
    virtual void Execute(pcstr args) { Engine.Event.Defer("KERNEL:disconnect"); }
};
//-----------------------------------------------------------------------
class CCC_VID_Reset : public IConsole_Command
{
public:
    CCC_VID_Reset(pcstr N) : IConsole_Command(N) { bEmptyArgsHandled = true; };
    virtual void Execute(pcstr args)
    {
        if (Device.b_is_Ready)
        {
            Device.Reset();
        }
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
        if (sscanf(args, "%d", &monitor) == 1 && monitor >= 0 && monitor < SDL_GetNumVideoDisplays())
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
class CCC_SND_Restart : public IConsole_Command
{
public:
    CCC_SND_Restart(pcstr N) : IConsole_Command(N) { bEmptyArgsHandled = true; };
    virtual void Execute(pcstr args)
    {
        GEnv.Sound->_restart();
    }
};

//-----------------------------------------------------------------------
// Rain look. The old sizes were hardcoded 2007 numbers for 800x600: a drop FIVE METRES
// long and thirty centimetres wide - streaks across the screen, not drops. Proper length
// follows exposure: a drop covers 0.7-1.3 m in a 60 fps frame at 40-80 m/s. ENGINE_API:
// consumed by xrEngine's rain simulation and the renderer's dxRainRender alike.
ENGINE_API float ps_r__rain_len = 2.0f;
ENGINE_API float ps_r__rain_width = 0.20f; // 0.08 does not read on screen
// Drop colour multiplier: weather configs paint drops dark grey-brown; real rain catches
// skylight and reads lighter than the background. Splashes get their own dimmer value -
// shared colour turned them into white grit ("hail") on dark ground.
ENGINE_API float ps_r__rain_bright = 2.2f;
ENGINE_API float ps_r__rain_splash_bright = 0.9f;
// Drops in the air around the player and their radius. Thinner drops need more of them.
// Count is EXPENSIVE: every birth raycasts the level for the landing point.
ENGINE_API int ps_r__rain_drops = 6000;
ENGINE_API float ps_r__rain_radius = 14.0f;
// Ground splash share per landed drop (stock refused every second hit) and splash life.
ENGINE_API float ps_r__rain_splash = 1.0f;
// Crown lifetime. Rain.cpp clamps this into the physical crown envelope [0.06, 0.18] s, so the
// registered range below is that envelope and nothing wider: a real crown peaks at 3 ms and is
// gone by 100 ms, and the old 0.30 default sat at the top of the envelope pretending to be a
// third of a second.
ENGINE_API float ps_r__rain_splash_time = 0.10f;

// QA diagnostic: log one average-FPS line every N seconds (0 = off). See device.cpp.
ENGINE_API int ps_r__fps_log = 0;
// Spent cartridge cases lying about at once (xrGame da_shells); the quality preset sets it.
ENGINE_API int ps_shells_max = 128;

// Exported: the renderer's final combine applies the same curve in the shader when the
// hardware gamma ramp is not in charge (windowed/borderless).
ENGINE_API float ps_gamma = 1.f, ps_brightness = 1.f, ps_contrast = 1.f;
class CCC_Gamma : public CCC_Float
{
public:
    CCC_Gamma(pcstr N, float* V) : CCC_Float(N, V, 0.5f, 1.5f) {}
    virtual void Execute(pcstr args)
    {
        CCC_Float::Execute(args);
        GEnv.Render->setGamma(ps_gamma);
        GEnv.Render->setBrightness(ps_brightness);
        GEnv.Render->setContrast(ps_contrast);
        GEnv.Render->updateGamma();
    }
};

//-----------------------------------------------------------------------
/*
#ifdef DEBUG
extern int g_bDR_LM_UsePointsBBox;
extern int g_bDR_LM_4Steps;
extern int g_iDR_LM_Step;
extern Fvector g_DR_LM_Min, g_DR_LM_Max;

class CCC_DR_ClearPoint : public IConsole_Command
{
public:
CCC_DR_ClearPoint(pcstr N) : IConsole_Command(N) { bEmptyArgsHandled = true; };
virtual void Execute(pcstr args) {
g_DR_LM_Min.x = 1000000.0f;
g_DR_LM_Min.z = 1000000.0f;

g_DR_LM_Max.x = -1000000.0f;
g_DR_LM_Max.z = -1000000.0f;

Msg("Local BBox (%f, %f) - (%f, %f)", g_DR_LM_Min.x, g_DR_LM_Min.z, g_DR_LM_Max.x, g_DR_LM_Max.z);
}
};

class CCC_DR_TakePoint : public IConsole_Command
{
public:
CCC_DR_TakePoint(pcstr N) : IConsole_Command(N) { bEmptyArgsHandled = true; };
virtual void Execute(pcstr args) {
Fvector CamPos = Device.vCameraPosition;

if (g_DR_LM_Min.x > CamPos.x) g_DR_LM_Min.x = CamPos.x;
if (g_DR_LM_Min.z > CamPos.z) g_DR_LM_Min.z = CamPos.z;

if (g_DR_LM_Max.x < CamPos.x) g_DR_LM_Max.x = CamPos.x;
if (g_DR_LM_Max.z < CamPos.z) g_DR_LM_Max.z = CamPos.z;

Msg("Local BBox (%f, %f) - (%f, %f)", g_DR_LM_Min.x, g_DR_LM_Min.z, g_DR_LM_Max.x, g_DR_LM_Max.z);
}
};

class CCC_DR_UsePoints : public CCC_Integer
{
public:
CCC_DR_UsePoints(pcstr N, int* V, int _min=0, int _max=999) : CCC_Integer(N, V, _min, _max) {};
virtual void Save (IWriter *F) {};
};
#endif
*/

ENGINE_API bool renderer_allow_override = false;

class CCC_renderer : public CCC_Token
{
    typedef CCC_Token inherited;

    u32 renderer_value = 0;
    static bool cmd_lock;

public:
    CCC_renderer(pcstr N) : inherited(N, &renderer_value, NULL) {};
    ~CCC_renderer() override {}
    void Execute(pcstr args) override
    {
        if ((renderer_allow_override == false) && (cmd_lock == true))
        {
            /*
             * It is a case when the renderer type was specified as
             * an application command line argument. This setting should
             * have the highest priority over other command invocations
             * (e.g. user config loading).
             * Since the Engine doesn't support switches between renderers
             * in runtime, it's safe to disable this command until restart.
             */
            Msg("Renderer is overrided by command line argument");
            return;
        }

        inherited::Execute(args);
        CrashReporter::SetRenderer(args);

        cmd_lock = true;
    }

    void Save(IWriter* F) override
    {
        if (renderer_allow_override == false)
        {   // Do not save forced value
            return;
        }

        tokens = VidQualityToken.data();
        inherited::Save(F);
    }

    const xr_token* GetToken() noexcept override
    {
        tokens = VidQualityToken.data();
        return inherited::GetToken();
    }
};
bool CCC_renderer::cmd_lock = false;

class CCC_soundDevice : public CCC_Token
{
    typedef CCC_Token inherited;

public:
    CCC_soundDevice(pcstr N) : inherited(N, &snd_device_id, NULL){};
    virtual ~CCC_soundDevice() {}
    virtual void Execute(pcstr args)
    {
        GetToken();
        if (!tokens)
            return;
        inherited::Execute(args);
    }

    void GetStatus(TStatus& S) override
    {
        GetToken();
        if (!tokens)
            return;
        inherited::GetStatus(S);
    }

    const xr_token* GetToken() noexcept override
    {
        tokens = Engine.Sound.GetDevicesList().data();
        return tokens;
    }

    virtual void Save(IWriter* F)
    {
        GetToken();
        if (!tokens)
            return;
        inherited::Save(F);
    }
};

//-----------------------------------------------------------------------

class CCC_ExclusiveMode : public IConsole_Command
{
private:
    typedef IConsole_Command inherited;

public:
    CCC_ExclusiveMode(pcstr N) : inherited(N) {}
    virtual void Execute(pcstr args)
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

    virtual void Save(IWriter* F) {}
};

class ENGINE_API CCC_HideConsole : public IConsole_Command
{
public:
    CCC_HideConsole(pcstr N) : IConsole_Command(N) { bEmptyArgsHandled = true; }
    virtual void Execute(pcstr args) { Console->Hide(); }
    void GetStatus(TStatus& S) override { S[0] = 0; }
    virtual void Info(TInfo& I) { xr_sprintf(I, sizeof(I), "hide console"); }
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

ENGINE_API float g_fov = 67.5f;
ENGINE_API float psHUD_FOV = 0.375f;
ENGINE_API float psHUD_FOV_def = 0.375f;
ENGINE_API int g_pause_in_background = 0;

// extern int psSkeletonUpdate;
extern int rsDVB_Size;
extern int rsDIB_Size;

extern int psNET_DedicatedSleep;

extern Flags32 psEnvFlags;
// extern float r__dtex_range;

extern int g_ErrorLineCount;

ENGINE_API int ps_r__Supersample = 1;
ENGINE_API int ps_r__WallmarksOnSkeleton = 0;
// Colour correction sliders (Options -> Video). 0.5 on every channel is a neutral white
// balance: whites stay white and the scene takes its colour from the light and the sky. The
// 0.42 / 0.50 / 0.65 the x86 build shipped was Dead Air's cold cast; a real camera shows none.
ENGINE_API float ps_r__color_base_r = 0.5f;
ENGINE_API float ps_r__color_base_g = 0.5f;
ENGINE_API float ps_r__color_base_b = 0.5f;
ENGINE_API float ps_r__color_add_r = 0.f;
ENGINE_API float ps_r__color_add_g = 0.f;
ENGINE_API float ps_r__color_add_b = 0.f;
ENGINE_API shared_str current_player_hud_sect{};
// Extra motion files mixed into the PLAYER HANDS model on load. The 3D PDA hand set ships as
// its own .omf, while the DA hands models enumerate their weapon omfs explicitly (no wildcard
// ref) - so the render-side loader appends this list, but only while the flag below is raised
// around the hands model_Create (ordinary models never pay for the lookup). The list itself is
// data-driven: player_hud fills it from dead_air_x64_pda3d.ltx.
ENGINE_API xr_vector<shared_str> g_player_hud_extra_omf;
// Per-rig-family overrides: when the hands model path contains `first`, the extra list is
// replaced by the matching `second` files (exo rigs carry a different bind pose, so the
// same animations exist retargeted per family). Data-driven from [player_hud_extra_omf_variants].
ENGINE_API xr_vector<std::pair<shared_str, shared_str>> g_player_hud_extra_omf_variants;
// Per hands model: `model file stem = omf path or dir\*.omf glob`, appended IN ADDITION to the
// lists above. Data-driven from [da_hud_animations] in system.ltx (the animation module).
ENGINE_API xr_vector<std::pair<shared_str, shared_str>> g_player_hud_extra_omf_by_model;
ENGINE_API int g_player_hud_model_loading = 0;
// 3D PDA screen state, published by the game each frame and bound to the pda screen shader:
// affects = (interference level, phase driver, brightness, boot flag) - the m_affects
// contract of the Gunslinger original; rect = the PDA face sub-rect inside $user$ui in UV
// (so the screen UVs are data, not geometry, and any pda*.xml layout keeps working).
ENGINE_API Fvector4 g_pda_screen_affects = {0.f, 0.f, 1.f, 0.f};
ENGINE_API Fvector4 g_pda_screen_rect = {0.f, 0.f, 1.f, 1.f};
// The first-person hud drawn mirrored on x (the left-handed mode): -1, else 1. Set once a frame by
// player_hud::update; renderers and gameplay read it instead of the console flag.
ENGINE_API float g_hud_mirror = 1.f;
// Screen-space bbox (uv min.xy, max.xy) of the held 3D PDA for the TAA exclusion: the
// device screen is a forward pass with no depth in the G-buffer, so reprojection under it
// follows the BACKGROUND and smears the display. Empty when min > max.
ENGINE_API Fvector4 g_pda_taa_bbox = {1.f, 1.f, 0.f, 0.f};
// Does the level being played hold any liquid collision at all? Measured once at load
// (Level_load.cpp) and read by the render DLL, which skips its per-frame scene grab without it.
ENGINE_API bool g_da_level_has_water = false;
// How many of the eight wave rows the water shader is allowed to evaluate. Rides the quality
// preset (xrRender_console.cpp) and is read back by the wave solver in Environment.cpp, so it
// has to live where both the render DLL and the engine can reach it.
ENGINE_API int ps_r__water_waves = 8;
// The rest of the water ladder. All of these are read on BOTH sides of the DLL boundary - the
// render targets and the shaders on one, the field solver and the rain service on the other -
// so they live here with the wave count rather than in xrRender_console.cpp.
// Ripple field resolution in texels; 0 means the field is not created at all and the surface
// falls back to the eight analytic ring slots. Read at renderer create.
ENGINE_API int ps_r__water_ripple = 512;
ENGINE_API int ps_r__visor_drops = 512;
ENGINE_API int ps_r__visor_drops_active = 0;
// What the renderer ACTUALLY created, published back by r2_rendertarget once the pair exists
// (0 when there is none). The wish above changes live on every preset sync while the targets
// are sized once, so the sea-state solver and the sim pass must read this and not the wish -
// otherwise the Laplacian taps land at half a texel and the field stops propagating.
ENGINE_API int ps_r__water_ripple_active = 0;
// What the camera under a water surface gets: 1 tint, 2 +fog, 3 +warp, 4 full.
ENGINE_API int ps_r__water_underwater = 3;
// Sun caustics under the water field, as a modulation of the sun term in the accum passes.
ENGINE_API int ps_r__water_caustics = 0;
// 1 = puddles are placed from the rain occlusion pass's fill map instead of value noise.
ENGINE_API int ps_r__puddle_fill = 1;
// Rain ladder: 1 base, 2 oriented splashes, 3 +streak lighting, 4 full.
ENGINE_API int ps_r__rain_quality = 2;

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
    // The hang watchdog (da_watchdog.h): a report and the main thread's stack after 15 s without a frame.
    CMD4(CCC_Integer, "dar_watchdog", &g_dar_watchdog, 0, 1);
    CMD3(CCC_Token, "animation_blend_curve", &AnimationBlend::g_curve, animation_blend_curve_token);

#ifdef DEBUG
    CMD3(CCC_Mask, "mt_particles", &psDeviceFlags, mtParticles);

    CMD1(CCC_DbgStrCheck, "dbg_str_check");
    CMD1(CCC_DbgStrDump, "dbg_str_dump");

    CMD3(CCC_Mask, "mt_sound", &psDeviceFlags, mtSound);
    CMD3(CCC_Mask, "mt_physics", &psDeviceFlags, mtPhysics);
    CMD3(CCC_Mask, "mt_network", &psDeviceFlags, mtNetwork);

    // Events
    CMD1(CCC_E_Dump, "e_list");
    CMD1(CCC_E_Signal, "e_signal");

    CMD3(CCC_Mask, "rs_clear_bb", &psDeviceFlags, rsClearBB);

    // CMD4(CCC_Float, "r__dtex_range", &r__dtex_range, 5, 175 );
    // CMD3(CCC_Mask, "rs_constant_fps", &psDeviceFlags, rsConstantFPS );
#endif // DEBUG

#ifndef MASTER_GOLD
    CMD3(CCC_Mask, "rs_detail", &psDeviceFlags, rsDrawDetails);
    CMD3(CCC_Mask, "rs_render_statics", &psDeviceFlags, rsDrawStatic);
    CMD3(CCC_Mask, "rs_render_dynamics", &psDeviceFlags, rsDrawDynamic);
    CMD3(CCC_Mask, "rs_render_particles", &psDeviceFlags, rsDrawParticles);
    CMD3(CCC_Mask, "rs_wireframe", &psDeviceFlags, rsWireframe);
#endif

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
    // CMD3(CCC_Mask, "rs_disable_objects_as_crows",&psDeviceFlags, rsDisableObjectsAsCrows );
    CMD1(CCC_Fullscreen, "rs_fullscreen");
    CMD3(CCC_Mask, "rs_stats", &psDeviceFlags, rsStatistic);
    CMD3(CCC_Mask, "rs_fps", &psDeviceFlags, rsShowFPS);
    CMD3(CCC_Mask, "rs_fps_graph", &psDeviceFlags, rsShowFPSGraph);
    CMD4(CCC_Float, "rs_vis_distance", &psVisDistance, 0.4f, 1.5f);

    CMD3(CCC_Mask, "rs_cam_pos", &psDeviceFlags, rsCameraPos);
#ifdef DEBUG
    CMD3(CCC_Mask, "rs_occ_draw", &psDeviceFlags, rsOcclusionDraw);
// CMD4(CCC_Integer, "rs_skeleton_update", &psSkeletonUpdate, 2, 128 );
#endif // DEBUG

    CMD2(CCC_Gamma, "rs_c_gamma", &ps_gamma);
    CMD2(CCC_Gamma, "rs_c_brightness", &ps_brightness);
    CMD2(CCC_Gamma, "rs_c_contrast", &ps_contrast);
    // The rain knobs are session overrides, not user.ltx lines. What rain LOOKS like (streak
    // size, brightness, splash share and lifetime, the drop volume's radius) is a look constant
    // re-applied by the preset sync, and the one genuine quality column - the drop budget -
    // rides the ladder once, downstream: dxRainRender scales this base by the r__rain_quality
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
        extern int ps_e_wind_dbg;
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
    // CMD4(CCC_Integer, "rs_vb_size", &rsDVB_Size, 32, 4096);
    // CMD4(CCC_Integer, "rs_ib_size", &rsDIB_Size, 32, 4096);

    // Texture manager
    CMD4(CCC_Integer, "texture_lod", &psTextureLOD, 0, 4);
    CMD4(CCC_Integer, "net_dedicated_sleep", &psNET_DedicatedSleep, 0, 64);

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
    CMD1(CCC_SND_Restart, "snd_restart");
    CMD3(CCC_Mask, "snd_acceleration", &psSoundFlags, ss_Hardware);
    CMD3(CCC_Mask, "snd_efx", &psSoundFlags, ss_EFX);
    CMD4(CCC_RuntimeInteger, "snd_geom_reverb", &psSoundGeomReverb, 0, 2);
    CMD4(CCC_RuntimeFloat, "snd_occlusion_hf", &psSoundOcclusionHF, 0.f, 6000.f);
    CMD3(CCC_Mask, "snd_use_float32", &psSoundFlags, ss_UseFloat32);
    CMD4(CCC_Integer, "snd_targets", &psSoundTargets, 4, 256);
    CMD4(CCC_Integer, "snd_cache_size", &psSoundCacheSizeMB, 4, 64);
    CMD3(CCC_Token, "snd_precache_all", &psSoundPrecacheAll, snd_precache_all_token);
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
    CMD3(CCC_Mask, "gamepad_invert_x", &psControllerFlags, ControllerInvertX);
    CMD3(CCC_Mask, "gamepad_invert_y", &psControllerFlags, ControllerInvertY);
    CMD4(CCC_Float, "gamepad_stick_sens_x", &psControllerStickSensX, 0.00001f, 2.0f);
    CMD4(CCC_Float, "gamepad_stick_sens_y", &psControllerStickSensY, 0.00001f, 2.0f);
    CMD4(CCC_Float, "gamepad_stick_inner_deadzone", &psControllerStickInnerDeadZone, 0.0f, 1.0f);
    CMD4(CCC_Float, "gamepad_stick_outer_deadzone", &psControllerStickOuterDeadZone, 0.0f, 1.0f);
    //CMD4(CCC_Float, "gamepad_stick_angular_deadzone", &psControllerStickAngularDeadZone, 0.0f, 1.0f);
    CMD4(CCC_Float, "gamepad_sensor_sens", &psControllerSensorSens, 0.01f, 3.f);
    CMD4(CCC_Float, "gamepad_sensor_deadzone", &psControllerSensorDeadZone, 0.001f, 1.f);
    CMD3(CCC_Mask,  "gamepad_sensors_enable", &psControllerFlags, ControllerEnableSensors);
    CMD4(CCC_Float, "gamepad_cursor_autohide_time", &psControllerCursorAutohideTime, 0.5f, 3.f);

    // Camera
    CMD2(CCC_Float, "cam_inert", &psCamInert);
    CMD2(CCC_Float, "cam_slide_inert", &psCamSlideInert);

    CMD1(CCC_renderer, "renderer");

    if (!GEnv.isDedicatedServer)
        CMD1(CCC_soundDevice, "snd_device");

    // psSoundRolloff = pSettings->r_float ("sound","rolloff"); clamp(psSoundRolloff, EPS_S, 2.f);
    psSoundOcclusionScale = pSettings->r_float("sound", "occlusion_scale");
    clamp(psSoundOcclusionScale, 0.1f, .5f);

    extern int g_Dump_Export_Obj;
    extern int g_Dump_Import_Obj;
    CMD4(CCC_Integer, "net_dbg_dump_export_obj", &g_Dump_Export_Obj, 0, 1);
    CMD4(CCC_Integer, "net_dbg_dump_import_obj", &g_Dump_Import_Obj, 0, 1);

#ifdef DEBUG
    CMD1(CCC_DumpOpenFiles, "dump_open_files");
#endif

    CMD1(CCC_ExclusiveMode, "input_exclusive_mode");
#if defined(XR_PLATFORM_WINDOWS) // XXX: enable (remove ifdef) when text console will be available on Linux
    extern int g_svTextConsoleUpdateRate;
    CMD4(CCC_Integer, "sv_console_update_rate", &g_svTextConsoleUpdateRate, 1, 100);
#endif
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
