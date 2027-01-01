// Copyright (c) 2026 Grizzly
// Released under the MIT licence, see License.txt

#include "StdAfx.h"
#include "interface/sources/Sources.h"

#include "base/item_def.h"
#include "base/section_defs.h"
#include "interface/GameUI.h"
#include "interface/HUDManager.h"
#include "level/map_manager.h"
#include "object/Level.h"
#include "player/Actor.h"
#include "xrEngine/IGame_Level.h"
#include "xrEngine/XR_IOConsole.h"
#include "xrInterface/Model/Options.h"
#include "xrInterface/Model/PdaPages.h"

namespace
{
// A set of colours: the commands of the console with their numbers.
using ColorSet = xr_vector<std::pair<xr_string, float>>;

struct ColorSets
{
    xr_vector<shared_str> names;
    xr_vector<ColorSet> sets;
};

// The sets of the options of the video (its [color_presets]), those of the modules included.
ColorSets read_color_sets()
{
    ColorSets read;
    string_path path;
    FS.update_path(path, "$game_config$", "dead_air_x64_video_options.ltx");
    if (!FS.exist(path))
        return read;
    const CInifile ini(path, TRUE);
    if (!ini.line_exist("color_presets", "order"))
        return read;

    const pcstr order = ini.r_string("color_presets", "order");
    for (int i = 0, count = _GetItemCount(order); i < count; ++i)
    {
        string128 id, section, command;
        strconcat(section, "color_preset_", _GetItem(order, i, id));
        if (!ini.section_exist(section))
            continue;
        ColorSet set;
        for (const CInifile::Item& number : ini.r_section(section).Data)
        {
            if (!ini.line_exist("rows", number.first))
                continue;
            _GetItem(ini.r_string("rows", number.first.c_str()), 1, command);
            if (Console->GetCommand(command))
                set.emplace_back(command, float(atof(number.second.c_str())));
        }
        strconcat(section, "ui_mm_color_preset_", id);
        read.names.emplace_back(section);
        read.sets.push_back(std::move(set));
    }
    return read;
}

const ColorSets& color_sets()
{
    static const ColorSets read = read_color_sets();
    return read;
}

ui::PictureColors picture_colors()
{
    const auto& [names, sets] = color_sets();
    const auto stands = [](const ColorSet& set) {
        return std::ranges::all_of(set, [](const auto& number) {
            const pcstr now = Console->GetString(number.first.c_str());
            return now && _abs(float(atof(now)) - number.second) <= 0.006f;
        });
    };
    const auto it = std::ranges::find_if(sets, stands);
    return { names, it != sets.end() ? int(it - sets.begin()) : -1 };
}

pcstr choose_colors(const int which)
{
    const auto& sets = color_sets().sets;
    if (which < 0 || size_t(which) >= sets.size())
        return nullptr;
    for (const auto& [command, number] : sets[which])
    {
        string256 line;
        xr_sprintf(line, "%s %g", command.c_str(), number);
        Console->Execute(line);
    }
    ui::options().Expire();
    return nullptr;
}

void read_options(ui::Options& options)
{
    options.colors = picture_colors();
    options.playing = g_pGameLevel && Actor();
    if (!options.playing.Get())
        return;
    const KindsOfMarks& marks = Level().MapManager().ShownKinds();
    options.marks = { marks.treasures, marks.quest_people, marks.secondary_tasks, marks.primary_objects };
}

pcstr show_option_marks(const ui::MapMarks& marks)
{
    ui::tasks().show_marks({.treasures = marks.caches,
        .primary_objects = marks.places,
        .secondary_tasks = marks.side_tasks,
        .quest_people = marks.people});
    ui::tasks().Expire();
    ui::options().Expire();
    return nullptr;
}

// The windows of a level, the talk with them: it is made once.
pcstr rebuild_windows()
{
    if (!g_pGameLevel || !Level().pHUD)
        return nullptr;
    HUD().OnUIReset();
    if (CGameUI* game = CurrentGameUI())
        game->ReinitDialogs();
    return nullptr;
}

std::optional<ui::ItemView> sample_item(const shared_str& section)
{
    if (!section.size() || !item_defs()[section].has_icon())
        return {};
    const ItemIcon& icon = item_icon(section);
    const Ivector2 size{ iFloor(icon.width), iFloor(icon.height) };
    ui::ItemView view;
    view.section = section;
    view.size = size;
    view.icon = { icon.texture, { iFloor(icon.x), iFloor(icon.y) }, size };
    return view;
}
} // namespace

void sources::attach_options()
{
    ui::Options& options = ui::options();
    options.SetSource([] { read_options(ui::options()); });
    options.show_marks.Set(&show_option_marks);
    options.choose_colors.Set(&choose_colors);
    options.rebuild.Set(&rebuild_windows);
    options.sample.Set(&sample_item);
}

void sources::detach_options()
{
    ui::Options& options = ui::options();
    options.SetSource({});
    options.show_marks.Set({});
    options.choose_colors.Set({});
    options.rebuild.Set({});
    options.sample.Set({});
}
