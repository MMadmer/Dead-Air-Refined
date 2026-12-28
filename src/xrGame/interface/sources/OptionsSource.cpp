// Copyright (c) 2026 Grizzly
// Released under the MIT licence, see License.txt

#include "StdAfx.h"
#include "interface/sources/Sources.h"

#include "base/item_def.h"
#include "base/section_defs.h"
#include "interface/GameUI.h"
#include "interface/HUDManager.h"
#include "object/Level.h"
#include "object/Screen.h"
#include "player/Actor.h"
#include "xrEngine/IGame_Level.h"
#include "xrInterface/Model/Options.h"

namespace
{
void read_options(ui::Options& options)
{
    options.playing = g_pGameLevel && Actor();
    if (!options.playing.Get())
        return;
    const screen::TaskMarks marks = screen::task_marks();
    options.marks = { marks.treasures, marks.quest_people, marks.secondary_tasks, marks.primary_objects };
}

pcstr show_option_marks(const ui::MapMarks& marks)
{
    screen::set_task_marks({ marks.caches, marks.people, marks.side_tasks, marks.places });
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
    options.rebuild.Set(&rebuild_windows);
    options.sample.Set(&sample_item);
}

void sources::detach_options()
{
    ui::Options& options = ui::options();
    options.SetSource({});
    options.show_marks.Set({});
    options.rebuild.Set({});
    options.sample.Set({});
    options.sees_level = false;
}
