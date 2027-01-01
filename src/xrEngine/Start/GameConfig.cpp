#include "stdafx.h"

#include "GameConfig.h"

#include "xrCore/Animation/AnimationBlendSettings.hpp"
#include "xrCore/Tuning.h"
#include "xrXms/xms_catalog.h"
#include "xrXms/xms_core.h"
#include "xrXms/xms_ltx.h"

CInifile* pGameIni = nullptr;

namespace
{
CInifile* read_config(pcstr name, const bool required, const bool save_at_end)
{
    string_path path;
    FS.update_path(path, "$game_config$", name);
    CInifile* config = xr_new<CInifile>(path, true, true, save_at_end);
    CHECK_OR_EXIT(config->section_count() || !required,
        make_string("Cannot find file %s.\nReinstalling application may fix this problem.", path));
    return config;
}

// The engine's file is called after the engine. An installation or an addon with one under an older name keeps working:
// the name of today is preferred, then the older ones, newest first.
pcstr engine_config_name()
{
    if (!FS.exist("$game_config$", GRIZZLY_INI_FILE))
        for (pcstr legacy : GRIZZLY_INI_FILE_LEGACY)
            if (FS.exist("$game_config$", legacy))
                return legacy;
    return GRIZZLY_INI_FILE;
}

// The sections of an optional file of the engine, over system.ltx. The way of a module's overlay keeps "[a]:b" parents,
// which are copied as a section is read from the sections read before it.
void lay_over(CInifile& settings, pcstr name)
{
    if (!FS.exist("$game_config$", name))
        return;
    if (IReader* file = FS.r_open("$game_config$", name))
    {
        string_path folder;
        FS.update_path(folder, "$game_config$", "");
        settings.xms_load_overlay(file, name, folder);
        FS.r_close(file);
    }
}

// Keys of the game's own sections. Each one is set on its section as the game's own line and reaches what inherits it; a
// section the game does not have is skipped: the file may name more than is installed. A module's patch of the file is one
// of those sections.
void set_keys(CInifile& settings, pcstr name)
{
    if (!FS.exist("$game_config$", name))
        return;
    string_path path;
    FS.update_path(path, "$game_config$", name);
    settings.xms_note_file(path);
    const CInifile keys(path, TRUE, TRUE, FALSE);
    u32 set = 0, skipped = 0;
    for (const CInifile::Sect* section : keys.sections())
    {
        if (!settings.section_exist(section->Name))
        {
            ++skipped;
            continue;
        }
        for (const auto& [key, value] : section->Data)
            if (key.size())
            {
                settings.xms_set_line(section->Name.c_str(), key.c_str(), value.c_str(), nullptr, 0);
                ++set;
            }
    }
    Msg("* [config] %s: %u key(s) set, %u section(s) the game does not have", name, set, skipped);
}
} // namespace

void ComposeGameConfig()
{
    // Sections two layers both have are merged while the tree is composed.
    XMS::SetLtxMergeEnabled(XMS::Active());

    CInifile& settings = *read_config("system.ltx", true, true);
    pSettings = &settings;
    CInifile& engine = *read_config(engine_config_name(), false, false);
    pSettingsGrizzly = &engine;
    pGameIni = read_config("game.ltx", true, true);

    // What the engine brings goes in before the modules, whose overlays inherit it and whose patches find it as they do
    // any other section of the game.
    lay_over(settings, "dead_air_x64_ai.ltx");
    lay_over(settings, "dead_air_x64_animals.ltx");
    lay_over(settings, "dead_air_x64_pda3d_items.ltx");
    lay_over(settings, "dead_air_x64_animations.ltx");
    lay_over(settings, "dead_air_x64_life.ltx");
    lay_over(settings, "dead_air_x64_gore.ltx");
    Tuning::Compose(settings);
    set_keys(settings, "dead_air_x64_aim_zoom.ltx");
    set_keys(settings, "dead_air_x64_lamps.ltx");
    set_keys(settings, "dead_air_x64_carried.ltx");

    XMS::ApplyConfigStage(&settings);
    // The two files read before that take what the modules patch of them like any later one.
    pGameIni->xms_apply_file_patches();
    engine.xms_apply_file_patches();

    AnimationBlend::LoadSettings(pSettings);
    const xr_string troubles = Tuning::ReadAll(settings);
    CHECK_OR_EXIT(troubles.empty(), make_string("The data of the engine are not whole (configs\\engine):%s", troubles.c_str()));
}

void TuneGameConfig(const pcstr section, const pcstr key, const pcstr value)
{
    const_cast<CInifile*>(pSettings)->xms_set_line(section, key, value, nullptr, 0);
    if (const xr_string troubles = Tuning::ReadAll(*pSettings); !troubles.empty())
        Msg("! [config] the data of the engine after the change:%s", troubles.c_str());
}

void DropGameConfig()
{
    Tuning::ForgetAll();
    xr_delete(const_cast<CInifile*&>(pSettings));
    xr_delete(const_cast<CInifile*&>(pSettingsGrizzly));
    xr_delete(pGameIni);
}
