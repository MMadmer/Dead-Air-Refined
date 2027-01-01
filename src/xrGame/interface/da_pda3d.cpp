// Copyright (c) 2026 Grizzly
// Released under the MIT licence, see License.txt

#include "StdAfx.h"
#include "player/da_pda3d.h"

#include "object/Level.h"
#include "player/Actor.h"
#include "interface/GameUI.h"
#include "xrInterface/Views/Pda/UIPdaWnd.h"
#include "interface/UITimeDilator.h"
#include "item/player_hud.h"
#include "object/Entity.h"
#include "xrInterface/Stage/UIDialogHolder.h"
#include "xrCore/Tuning.h"
#include "xrEngine/IGame_Level.h"
#include "xrScriptEngine/script_function.hpp"
#include "xrUICore/Windows/UIWindow.h"

extern Fvector4 g_pda_screen_affects;
extern Fvector4 g_pda_screen_rect;
extern Fvector4 g_pda_taa_bbox;
extern float psHUD_FOV;
extern float g_hud_mirror;

int g_pda3d_dbg = 0;

namespace da_pda3d
{
namespace
{
struct DeviceGlass
{
    float asks_scripts_every, shortest_start, start_interference, fault_held, drawn_around;
    void Read(const Tuning::Section& in)
    {
        in(asks_scripts_every, "asks_scripts_every");
        in(shortest_start, "shortest_start");
        in(start_interference, "start_interference");
        in(fault_held, "fault_held");
        in(drawn_around, "drawn_around");
    }
};
const Tuning::Table<DeviceGlass> g_glass{"engine_pda_device"};

struct SCfg
{
    bool loaded{};
    bool available{};
    shared_str animator_section;
    float boot_time{1.2f};
    float blackout_level{0.42f};
    float power_low{0.05f};
    float brightness{1.f};
    // Parts of the motion that raises the device: where the screen lights up and starts, and where the window is live. It
    // starts while the device rises and is done as the device settles.
    float screen_on_mark{0.06f};
    float boot_done_mark{0.85f};
    // How fast the interference comes and goes, a second.
    float interference_ramp{0.15f};
    // Parts of the screen that the body of the device hides: at the left, the top, the right and the bottom.
    Fvector4 hidden_edges{};
    // The stick: a step in milliseconds and the way of the cursor in it that is none.
    u32 joystick_period{100};
    float joystick_deadzone{2.f};
    xr_vector<std::pair<shared_str, float>> level_interference;
};
SCfg cfg;

bool on_device{}; // the window was opened on the device
bool presenter{};
bool focused{};
bool unzoom_request{};

bool glass_seen{}; // on the device in the hands, or as a window of the interface

// What the scripts know of the screen: the charge and the interference, 0 to 1. They are asked while the glass is seen.
struct ScriptSource
{
    CScriptFunction<float> ask;
    float otherwise;
    float value{otherwise};

    void refresh() { value = ask.find() ? clampr(ask(), 0.f, 1.f) : otherwise; }
};
ScriptSource power{CScriptFunction<float>("dead_air_x64_pda3d.get_power"), 1.f};
ScriptSource interference{CScriptFunction<float>("dead_air_x64_pda3d.get_interference"), 0.f};
constexpr float dark_from = 0.41f; // the blackout of model_pda_screen.ps
float script_at{};

float level_interference{};
float x_smooth{};
float phase_at{};
float phase{};

// The screen is dark until the first and starts until the second.
float screen_on_at{-1.f};
float boot_until{-1.f};

void load_cfg()
{
    if (cfg.loaded)
        return;
    cfg.loaded = true;
    string_path path;
    FS.update_path(path, "$game_config$", "dead_air_x64_pda3d.ltx");
    if (!FS.exist(path))
    {
        Msg("! [pda3d] dead_air_x64_pda3d.ltx not found: the PDA is a window");
        return;
    }
    const CInifile ini(path, TRUE);
    pcstr const section = "pda3d";
    if (!ini.section_exist(section))
        return;
    ini.read_if_exists(cfg.boot_time, section, "boot_time");
    ini.read_if_exists(cfg.blackout_level, section, "blackout_level");
    ini.read_if_exists(cfg.power_low, section, "power_low_threshold");
    ini.read_if_exists(cfg.brightness, section, "brightness");
    ini.read_if_exists(cfg.screen_on_mark, section, "screen_on_mark");
    ini.read_if_exists(cfg.boot_done_mark, section, "boot_done_mark");
    ini.read_if_exists(cfg.interference_ramp, section, "interference_ramp");
    ini.read_if_exists(cfg.joystick_period, section, "joystick_update_period");
    ini.read_if_exists(cfg.joystick_deadzone, section, "joystick_deadzone");
    ini.read_if_exists(cfg.hidden_edges, section, "hidden_edges");
    cfg.screen_on_mark = clampr(cfg.screen_on_mark, 0.f, 1.f);
    cfg.boot_done_mark = clampr(cfg.boot_done_mark, cfg.screen_on_mark, 1.f);
    if (cfg.interference_ramp <= 0.f)
        cfg.interference_ramp = SCfg{}.interference_ramp;
    cfg.joystick_period = std::max(cfg.joystick_period, 16u);
    if (ini.section_exist("pda3d_interference_levels"))
        for (const auto& [name, value] : ini.r_section("pda3d_interference_levels").Data)
            if (name.size() && value.size())
                cfg.level_interference.emplace_back(name, float(atof(value.c_str())));

    cfg.animator_section = ini.read_if_exists<pcstr>(section, "animator_section", "");
    if (!cfg.animator_section.size() || !pSettings->section_exist(cfg.animator_section))
    {
        Msg("! [pda3d] no section of the device: the PDA is a window");
        return;
    }
    const shared_str hud = pSettings->read_if_exists<pcstr>(cfg.animator_section, "hud", "");
    if (!hud.size() || !pSettings->section_exist(hud) || !player_hud::installed_item(hud))
    {
        Msg("! [pda3d] section [%s] has no model for the hands: the PDA is a window", cfg.animator_section.c_str());
        return;
    }
    cfg.available = true;
}

// The place in the canvas of the whole screen of the model, its hidden edges with it, so that the window lies in what is
// seen. A mirrored device has the right edge at the left (model_pda_screen.ps).
Fvector4 within_edges(const Fvector4& window)
{
    Fvector4 hidden = cfg.hidden_edges;
    if (g_hud_mirror < 0.f)
        std::swap(hidden.x, hidden.z);
    const float wide = window.z / (1.f - hidden.x - hidden.z), high = window.w / (1.f - hidden.y - hidden.w);
    return {window.x - hidden.x * wide, window.y - hidden.y * high, wide, high};
}

void refresh_scripts()
{
    power.refresh();
    interference.refresh();
    script_at = Device.fTimeGlobal + g_glass->asks_scripts_every;
}

// The interference is the strongest there is. A battery that is empty goes past the shader's blackout by the same number
// (model_pda_screen.ps).
float wanted_interference()
{
    const float worst = std::max(level_interference, interference.value);
    return power.value <= cfg.power_low ? std::max(worst, cfg.blackout_level) : worst;
}

CUIPdaWnd* pda_wnd()
{
    CGameUI* ui = CurrentGameUI();
    return ui ? ui->GetPdaMenuPtr() : nullptr;
}

void look_at_glass(const bool seen)
{
    if (std::exchange(glass_seen, seen) == seen)
        return;
    if (seen)
        refresh_scripts();
    x_smooth = seen ? wanted_interference() : 0.f;
}

enum class EDir : u8
{
    Idle,
    Up,
    UpRight,
    Right,
    DownRight,
    Down,
    DownLeft,
    Left,
    UpLeft,
    Click
};
struct SJoystick
{
    Fvector2 accum{};
    EDir dir{EDir::Idle};
    u32 next_step{};
    bool click_pending{};
} joy;

EDir dir_by_angle(float a)
{
    // Eight sectors with their middles on the axes. The y of the screen grows downward, so +y is Down.
    constexpr float S = PI / 8.f; // half-sector
    if (a >= -S && a < S)
        return EDir::Right;
    if (a >= S && a < 3 * S)
        return EDir::DownRight;
    if (a >= 3 * S && a < 5 * S)
        return EDir::Down;
    if (a >= 5 * S && a < 7 * S)
        return EDir::DownLeft;
    if (a >= -3 * S && a < -S)
        return EDir::UpRight;
    if (a >= -5 * S && a < -3 * S)
        return EDir::Up;
    if (a >= -7 * S && a < -5 * S)
        return EDir::UpLeft;
    return EDir::Left;
}

// The device's screen is a forward pass without depth of its own: what is reprojected under it follows the background, so
// the temporal passes leave its place in the picture alone (da_taa.ps).
void bound_device()
{
    g_pda_taa_bbox.set(1.f, 1.f, 0.f, 0.f);
    if (!presenter || !g_player_hud)
        return;
    g_player_hud->pose();
    const attachable_hud_item* const held = g_player_hud->attached_item(0);
    IRenderVisual* const visual = held && held->m_model ? held->m_model->dcast_RenderVisual() : nullptr;
    if (!visual)
        return;

    // The projection of the hands in this frame.
    Fmatrix proj;
    proj.build_projection(deg2rad(psHUD_FOV * Device.fFOV), Device.fASPECT, 0.05f, 100.f);
    Fmatrix view_proj, to_clip;
    view_proj.mul(proj, Device.mView);
    to_clip.mul(view_proj, held->m_item_transform); // with the w row
    const Fbox& box = visual->getVisData().box;
    Fvector2 mn{2.f, 2.f}, mx{-2.f, -2.f};
    for (int i = 0; i < 8; ++i)
    {
        Fvector corner;
        box.getpoint(i, corner);
        Fvector4 clip;
        to_clip.transform(clip, corner);
        if (clip.w <= 0.01f)
            return;
        const float x = clip.x / clip.w * 0.5f + 0.5f;
        const float y = clip.y / clip.w * -0.5f + 0.5f;
        mn.x = std::min(mn.x, x);
        mn.y = std::min(mn.y, y);
        mx.x = std::max(mx.x, x);
        mx.y = std::max(mx.y, y);
    }
    const float m = g_glass->drawn_around;
    g_pda_taa_bbox.set(clampr(mn.x - m, 0.f, 1.f), clampr(mn.y - m, 0.f, 1.f), clampr(mx.x + m, 0.f, 1.f),
        clampr(mx.y + m, 0.f, 1.f));
}
} // namespace

bool available()
{
    load_cfg();
    return cfg.available;
}

const shared_str& animator_section()
{
    load_cfg();
    return cfg.animator_section;
}

bool show_window()
{
    const CActor* const actor = Actor();
    CUIPdaWnd* const pda = pda_wnd();
    if (!available() || !actor || !actor->g_Alive() || !actor->HUDview() || !pda || pda->IsShown())
        return false;
    on_device = true;
    pda->SetOnDevice(true);
    CurrentGameUI()->AddDialogToRender(pda); // Show(true) is its own: the info portions once
    return true;
}

void hide_window()
{
    if (!window_shown())
        return;
    give_cursor();
    on_device = false;
    CurrentGameUI()->RemoveDialogToRender(pda_wnd()); // Show(false) is its own
}

bool window_shown()
{
    if (!on_device)
        return false;
    const CUIPdaWnd* const pda = pda_wnd();
    on_device = pda && pda->IsShown();
    return on_device;
}

bool toggle()
{
    if (!window_shown())
        return show_window();
    if (focused)
        request_unzoom();
    else
        hide_window();
    return true;
}

void set_presenter_active(bool active)
{
    presenter = active;
    if (active)
        look_at_glass(true);
}
bool presenter_active() { return presenter; }

void take_cursor()
{
    if (focused || !window_shown())
        return;
    // The window is shown already, so it is given the input alone. It does not stop who walks (CUIPdaWnd::StopAnyMove).
    focused = true;
    unzoom_request = false;
    joy = {};
    CurrentGameUI()->FocusHeldDialog(pda_wnd(), true);
    TimeDilator()->SetCurrentMode(UITimeDilator::Pda);
}

void give_cursor()
{
    if (!std::exchange(focused, false))
        return;
    if (CUIPdaWnd* const pda = pda_wnd())
        CurrentGameUI()->UnfocusHeldDialog(pda);
    TimeDilator()->SetCurrentMode(UITimeDilator::None);
}

bool ui_focused() { return focused; }

void request_unzoom() { unzoom_request = true; }
bool consume_unzoom_request() { return std::exchange(unzoom_request, false); }

bool want_rt() { return window_shown() || g_pda3d_dbg > 0; }

float torn() { return std::min(x_smooth / dark_from, 1.f); }
bool dark() { return x_smooth >= dark_from; }

void joystick_accum(float dx, float dy)
{
    joy.accum.x += dx;
    joy.accum.y += dy;
}

void joystick_click() { joy.click_pending = true; }

bool joystick_step()
{
    const u32 now = Device.dwTimeGlobal;
    if (now < joy.next_step)
        return false;
    joy.next_step = now + cfg.joystick_period;

    EDir dir = EDir::Idle;
    if (joy.click_pending)
        dir = EDir::Click;
    else if (_abs(joy.accum.x) >= cfg.joystick_deadzone || _abs(joy.accum.y) >= cfg.joystick_deadzone)
        // the thumb of a mirrored hud pushes the stick to the side the cursor goes
        dir = dir_by_angle(atan2f(joy.accum.y, g_hud_mirror < 0.f ? -joy.accum.x : joy.accum.x));

    joy.click_pending = false;
    joy.accum.set(0.f, 0.f);
    return std::exchange(joy.dir, dir) != dir;
}

const char* joystick_suffix()
{
    switch (joy.dir)
    {
    case EDir::Up: return "_up";
    case EDir::UpRight: return "_up_right";
    case EDir::Right: return "_right";
    case EDir::DownRight: return "_down_right";
    case EDir::Down: return "_down";
    case EDir::DownLeft: return "_down_left";
    case EDir::Left: return "_left";
    case EDir::UpLeft: return "_up_left";
    case EDir::Click: return "_click";
    default: return "";
    }
}

void on_shown(u32 motion_start_ms, u32 motion_end_ms)
{
    const float now = Device.fTimeGlobal;
    if (motion_end_ms > motion_start_ms)
    {
        const float whole = float(motion_end_ms - motion_start_ms) / 1000.f;
        const float elapsed = float(s32(Device.dwTimeGlobal - motion_start_ms)) / 1000.f;
        screen_on_at = now + (cfg.screen_on_mark * whole - elapsed);
        boot_until = now + (cfg.boot_done_mark * whole - elapsed);
    }
    else
    {
        screen_on_at = now;
        boot_until = now + cfg.boot_time;
    }
    boot_until = std::max(boot_until, screen_on_at + g_glass->shortest_start);

    if (g_pda3d_dbg > 0)
        Msg("* [pda3d] boot: screen on at +%.2fs, ui live at +%.2fs", screen_on_at - now, boot_until - now);
}

void reset()
{
    load_cfg();
    // The window that had the cursor went with its level, the slowed time did not.
    if (std::exchange(focused, false))
        TimeDilator()->SetCurrentMode(UITimeDilator::None);
    set_presenter_active(false);
    look_at_glass(false);
    on_device = unzoom_request = false;
    screen_on_at = -1.f;
    boot_until = -1.f;
    joy = {};

    level_interference = 0.f;
    const shared_str level = g_pGameLevel ? Level().name() : shared_str{};
    for (const auto& [name, value] : cfg.level_interference)
        if (name == level)
            level_interference = value;
}

void update()
{
    bound_device();
    load_cfg();
    const CUIPdaWnd* const window = pda_wnd();
    look_at_glass(presenter || (window && window->IsShown()));
    if (!glass_seen)
        return;

    const float now = Device.fTimeGlobal;
    if (now >= script_at)
        refresh_scripts();
    // It comes and goes as a wave, never at once.
    const float max_step = cfg.interference_ramp * Device.fTimeDelta;
    x_smooth += clampr(wanted_interference() - x_smooth, -max_step, max_step);
    if (!presenter)
        return;

    // The shader shows the start while `a` is set and x is past 0.08, so x is lifted there after the wave and not by it.
    const bool booting = boot_until > 0.f && now >= screen_on_at && now < boot_until;
    const float x_out = booting ? std::max(x_smooth, g_glass->start_interference) : x_smooth;

    // What drives the tear and the shift of the picture. Held for a moment it is a fault of the tube, new in every frame it
    // would be white noise.
    if (now >= phase_at)
    {
        phase_at = now + g_glass->fault_held;
        phase = ::Random.randF(0.f, 1.f);
    }

    const float bright = (screen_on_at > 0.f && now < screen_on_at) ? 0.f : cfg.brightness;
    g_pda_screen_affects.set(x_out, phase, bright, booting ? 1.f : 0.f);

    // The part of the canvas that is the face of the device, by the layout of this moment.
    if (CUIPdaWnd* pda = pda_wnd())
    {
        Fvector4 uv;
        if (pda->GetScreenRectUV(uv))
            g_pda_screen_rect = within_edges(uv);
    }
}
} // namespace da_pda3d
