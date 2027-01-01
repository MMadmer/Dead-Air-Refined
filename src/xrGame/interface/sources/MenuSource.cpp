// Copyright (c) 2026 Grizzly
// Released under the MIT licence, see License.txt

#include "StdAfx.h"
#include "interface/sources/Sources.h"

#include "alife/save_catalog.h"
#include "alife/saved_group.h"
#include "base/alife_space.h"
#include "interface/MainMenu.h"
#include "interface/PhotoMode.h"
#include "xrInterface/Model/xms_screens.h"
#include "object/game_cl_base.h"
#include "player/Actor.h"
#include "xrCore/Platform/File.h"
#include "xrCore/Platform/System.h"
#include "xrCore/Tuning.h"
#include "xrEngine/IGame_Level.h"
#include "xrLocalization/StringTable.h"
#include "xrScriptEngine/script_engine.hpp"
#include "xrInterface/Model/Menu.h"
#include "xrServices/ContentService.h"
#include "xrServices/ModOptOut.h"

#include <ctime>
#include <string_view>

extern string_path g_last_saved_game;

namespace
{
struct MenuSaves
{
    u32 counted_every;
    void Read(const Tuning::Section& in) { in(counted_every, "counted_every"); }
};
const Tuning::Table<MenuSaves> g_saves{"engine_menu_saves"};

shared_str menu_notice()
{
    const xr_vector<shared_str>& mods = ModOptOut::DisablingMods();
    if (mods.empty())
        return {};
    xr_string words = StringTable().translate("ui_mm_auto_update_disabled").c_str();
    for (size_t i = 0; i < mods.size(); ++i)
        words.append(i ? ", " : " ").append(mods[i].c_str());
    return words.c_str();
}

pcstr menu_alarm()
{
    if (!ContentService::PlayBlocked())
        return "";
    const ContentService::Snapshot now = ContentService::GetSnapshot();
    if (now.state == ContentService::State::Recovery || !now.repairable)
        return "ui_mm_content_reinstall";
    if (now.state == ContentService::State::Repairing)
        return "ui_mm_content_downloading";
    return now.state == ContentService::State::Repaired ? "ui_mm_content_restart" : "ui_mm_content_incomplete";
}

void count_saves(ui::Menu& menu)
{
    FS_FileSet files;
    FS.file_list(files, "$game_saves$", FS_ListFiles | FS_RootOnly, "*" SAVE_EXTENSION);
    menu.saves = !files.empty();
    // Without a game the newest is loaded, whichever that is.
    menu.last = g_pGameLevel ? SaveCatalog::is_there(g_last_saved_game) : !files.empty();
}

pcstr menu_page()
{
    if (!g_pGameLevel || !g_pGameLevel->bReady)
        return SaveCatalog::is_there(g_last_saved_game) ? "menu_main_last_save" : "menu_main";
    return Actor() && !Actor()->g_Alive() ? "menu_main_single_dead" : "menu_main_single";
}

pcstr menu_difficulty()
{
    switch (g_SingleGameDifficulty)
    {
    case egdNovice: return "btn_novice";
    case egdStalker: return "btn_stalker";
    case egdVeteran: return "btn_veteran";
    default: return "btn_master";
    }
}

// 24.12, 18:05; of another year 24.12.2025, 18:05.
shared_str written_at(pcstr name)
{
    const std::string path = SavedGroups::find(name);
    const auto file = path.empty() ? std::nullopt : Platform::file_info(path.c_str());
    if (!file)
        return {};
    const std::tm at = Platform::local_time(file->modified), now = Platform::local_time(std::time(nullptr));
    string32 words;
    if (at.tm_year == now.tm_year)
        xr_sprintf(words, "%02d.%02d, %02d:%02d", at.tm_mday, at.tm_mon + 1, at.tm_hour, at.tm_min);
    else
        xr_sprintf(words, "%02d.%02d.%d, %02d:%02d", at.tm_mday, at.tm_mon + 1, at.tm_year + 1900, at.tm_hour, at.tm_min);
    return words;
}

// The saves the game makes by itself: what the name ends with before its number, and what they are called.
constexpr std::pair<std::string_view, pcstr> OwnSaves[]{{" - quicksave", "st_dax64_save_quick"}, {" - autosave", "st_dax64_save_auto"},
    {"campfire_autosave", "st_dax64_save_auto"}, {"campfire_save", "st_dax64_save_campfire"}, {"sleep_autosave", "st_dax64_save_sleep"}};

shared_str save_title(std::string_view name)
{
    const size_t digits = name.find_last_not_of("0123456789") + 1;
    const std::string_view word = name.substr(0, digits), number = name.substr(digits);
    for (const auto& [end, title] : OwnSaves)
    {
        // " - " follows the name of the user.
        if (end.front() == ' ' ? !word.ends_with(end) : word != end)
            continue;
        xr_string words = StringTable().translate(title).c_str();
        if (!number.empty())
            words.append(" ").append(number);
        return words.c_str();
    }
    return {};
}

ui::SaveLine save_line(pcstr name)
{
    ui::SaveLine shown;
    string_path picture;
    shown.title = save_title(name);
    shown.written = written_at(name);
    shown.pictured = FS.exist(picture, "$game_saves$", name, ".dds");
    if (const std::optional<SaveCatalog::Line> line = SaveCatalog::line_if_read(name))
    {
        shown.state = line->known ? ui::SaveLine::State::Whole : ui::SaveLine::State::Damaged;
        shown.level = line->level_name.c_str();
    }
    return shown;
}

pcstr ask_menu_music(const SoundMusicList& own)
{
    const XmsScreens::Choice& choice = XmsScreens::CurrentMenu();
    SoundMusicList music = choice.music;
    if (choice.game_music)
        music.tracks.insert(music.tracks.end(), own.tracks.begin(), own.tracks.end());
    MainMenu()->AskMusic(music);
    return nullptr;
}

void leave_menu()
{
    if (MainMenu()->IsActive())
        MainMenu()->Activate(false);
}

// What the key does: the script counts the quick saves and knows where the game forbids them.
pcstr ask_quick_save()
{
    leave_menu();
    luabind::functor<bool> save;
    if (GEnv.ScriptEngine->functor("level_input.action_quick_save", save))
        save();
    else
        Console->Execute("save");
    return nullptr;
}

pcstr ask_photo()
{
    leave_menu();
    return PhotoMode::Open() ? nullptr : "st_photo_not_now";
}
} // namespace

void sources::attach_menu()
{
    ui::Menu& menu = ui::menu();
    menu.SetSource([&menu, counted = 0u, mods = size_t(-1), words = 0u]() mutable {
        if (!counted || Device.dwTimeContinual - counted > g_saves->counted_every)
        {
            counted = _max(1u, Device.dwTimeContinual);
            count_saves(menu);
        }
        menu.blocked = ContentService::PlayBlocked();
        menu.alarm = menu_alarm();
        // The list only grows: a mod declares itself.
        const size_t now = ModOptOut::DisablingMods().size();
        const u32 spoken = CStringTable::Revision();
        if (std::exchange(mods, now) != now || std::exchange(words, spoken) != spoken)
            menu.notice = menu_notice();
    });
    menu.page.Set(menu_page);
    menu.difficulty.Set(menu_difficulty);
    menu.save.Set(save_line);
    menu.music.Set(ask_menu_music);
    menu.mods.Set([]() -> pcstr { MainMenu()->ShowModsDialog(); return nullptr; });
    menu.report.Set([]() -> pcstr { MainMenu()->ShowBugReportDialog(); return nullptr; });
    menu.quick_save.Set(ask_quick_save);
    menu.photo.Set(ask_photo);
}

void sources::detach_menu()
{
    ui::Menu& menu = ui::menu();
    menu.SetSource({});
    menu.page.Set({});
    menu.difficulty.Set({});
    menu.save.Set({});
    menu.music.Set({});
    menu.mods.Set({});
    menu.report.Set({});
    menu.quick_save.Set({});
    menu.photo.Set({});
}
