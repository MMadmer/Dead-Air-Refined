// Copyright (c) 2026 Grizzly
// Released under the MIT licence, see License.txt
#include "stdafx.h"

#include "xrEngine/Accessibility.h"

#include "xrEngine/XR_IOConsole.h"
#include "xrEngine/xr_ioc_cmd.h"
#include "xrCore/Platform/System.h"
#include "xrCore/Tuning.h"

AccessibilityOptions g_accessibility;

namespace
{
// What the options leave of the game (configs\engine\accessibility.ltx).
struct EasedGame
{
    float calm_flash;

    void Read(const Tuning::Section& in) { in(calm_flash, "calm_flash", 0.f, 1.f); }
};
const Tuning::Table<EasedGame> g_eased_game{"engine_accessibility"};

const xr_token sight_tokens[] = { { "off", 0 }, { "protanopia", 1 }, { "deuteranopia", 2 }, { "tritanopia", 3 }, { nullptr, 0 } };
const xr_token marks_tokens[] = { { "off", 0 }, { "colored", 1 }, { "world_muted", 2 }, { nullptr, 0 } };
const xr_token sounds_tokens[] = { { "off", 0 }, { "dangerous", 1 }, { "all", 2 }, { nullptr, 0 } };
const xr_token narrator_tokens[] = { { "off", 0 }, { "menus", 1 }, { "menus_and_messages", 2 }, { nullptr, 0 } };
} // namespace

float AccessibilityOptions::flash() const { return calm_lights ? g_eased_game->calm_flash : 1.f; }

void register_accessibility_commands()
{
    AccessibilityOptions& options = g_accessibility;
    // These are the defaults: what the player has chosen comes after them, with his settings.
    const auto [screen_reader, high_contrast] = Platform::assistance();
    if (screen_reader)
        options.narrator = u32(AccessibilityOptions::Narrator::MenusAndMessages);
    options.contrast = high_contrast;

    CMD3(CCC_Token, "acc_sight", &options.sight, sight_tokens);
    CMD4(CCC_Float, "acc_sight_strength", &options.sight_strength, 0.f, 1.f);
    CMD3(CCC_Token, "acc_marks", &options.marks, marks_tokens);
    CMD3(CCC_Token, "acc_narrator", &options.narrator, narrator_tokens);
    CMD4(CCC_Float, "acc_narrator_speed", &options.narrator_speed, -1.f, 1.f);
    CMD4(CCC_Float, "acc_narrator_volume", &options.narrator_volume, 0.f, 1.f);

    CMD3(CCC_Token, "acc_sounds", &options.sounds, sounds_tokens);
    CMD4(CCC_Integer, "acc_deafening", (int*)&options.deafening, 0, 1);

    CMD4(CCC_Float, "acc_camera_shake", &options.camera_shake, 0.f, 1.f);
    CMD4(CCC_Float, "acc_head_bob", &options.head_bob, 0.f, 1.f);
    CMD4(CCC_Float, "acc_hands_sway", &options.hands_sway, 0.f, 1.f);
    CMD4(CCC_Float, "acc_screen_effects", &options.screen_effects, 0.f, 1.f);
    CMD4(CCC_Integer, "acc_calm_lights", (int*)&options.calm_lights, 0, 1);
    CMD4(CCC_Integer, "acc_middle_dot", (int*)&options.middle_dot, 0, 1);

    CMD4(CCC_Integer, "acc_lean_toggle", (int*)&options.lean_toggle, 0, 1);
    CMD4(CCC_Float, "acc_aim_sway", &options.aim_sway, 0.f, 1.f);

    CMD4(CCC_Float, "acc_game_speed", &options.game_speed, 0.5f, 1.f);
    CMD4(CCC_Float, "acc_damage_taken", &options.damage_taken, 0.1f, 1.f);
    CMD4(CCC_Float, "acc_message_time", &options.message_time, 1.f, 3.f);
}
