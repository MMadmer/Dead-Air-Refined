// Copyright (c) 2026 Grizzly
// Released under the MIT licence, see License.txt

#include "StdAfx.h"
#include "Words.h"
#include "interface/sources/Sources.h"

#include "alife/xrServer_Objects_ALife.h"
#include "interface/MapSpotsFile.h"
#include "interface/map_script.h"
#include "interface/sources/SourceData.h"
#include "interface/sources/TaskCard.h"
#include "interface/ui/UIInventoryUtilities.h"
#include "level/GameTask.h"
#include "level/GametaskManager.h"
#include "level/map_manager.h"
#include "object/Level.h"
#include "player/Actor.h"
#include "xrCore/Tuning.h"
#include "xrLocalization/StringTable.h"
#include "xrScriptEngine/script_engine.hpp"
#include "xrUICore/PropertiesBox/UIPropertiesBox.h"
#include "xrUICore/ui_base.h"

#include <algorithm>
#include <array>

namespace
{
struct MapView
{
    float passage_within, storey, moved_by, turned_by;
    void Read(const Tuning::Section& in)
    {
        in(passage_within, "passage_within");
        in(storey, "storey");
        in(moved_by, "moved_by", 0.0001f);
        in(turned_by, "turned_by", 0.0001f);
    }
};
const Tuning::Table<MapView> g_view{"engine_map_view"};

// ---- the names of the marks
MapLocationId location_of(const ui::MarkId id)
{
    return {id & MapLocationId::MaxSlot, id >> MapLocationId::SlotBits};
}

ui::MarkId mark_of(const MapLocationId id) { return id.generation() << MapLocationId::SlotBits | id.slot(); }

CMapLocation* find_location(const ui::MarkId id) { return Level().MapManager().Find(location_of(id)); }

// ---- the marks
// What a map cannot show is no change.
float rounded_to(const float value, const float step) { return floorf(value / step + 0.5f) * step; }
Fvector2 place_on_map(const Fvector& place)
{
    const float step = g_view->moved_by;
    return {rounded_to(place.x, step), rounded_to(place.z, step)};
}

ui::MarkLook look_of(const CMapLocation& location, const bool on_level)
{
    CMapManager& manager = Level().MapManager();
    const auto styled = [&](const CMapLocation& from) -> const MapSpotLook& {
        const MapSpotStyle& style = manager.Styles()[from.Style()];
        return on_level ? style.level : style.mini;
    };

    if (location.IsRelation())
    {
        // What somebody is to the player gives way to any other mark over him.
        const bool has_another = manager.Locations().FindOf(location.ObjectID(), [&](const CMapLocation& other) {
            return other.Id() != location.Id() && styled(other).spot != MapSpotLook::Nothing;
        });
        if (!location.RelationVisible() || has_another)
            return {};
    }

    const MapSpotStyle& style = manager.Styles()[location.Style()];
    const MapSpotLook& look = on_level && style.complex.spot != MapSpotLook::Nothing ? style.complex : styled(location);
    if (look.spot == MapSpotLook::Nothing)
        return {};
    const bool pointed = location.PointerEnabled();
    return {look.spot, pointed ? look.pointer : MapSpotLook::Nothing, pointed ? look.border : look.border_inactive};
}

std::optional<Fvector2> way_out(const CSE_ALifeDynamicObject& object)
{
    const CActor* const actor = Actor();
    const Fvector* const exit = actor ? Level().MapManager().Routes().WayOut(*actor, object.m_tGraphID) : nullptr;
    if (!exit || actor->Position().distance_to_sqr(*exit) <= _sqr(g_view->passage_within))
        return {};
    return Fvector2{exit->x, exit->z};
}

// The marks of the tasks lie over all others: whoever gave a task often stands where it leads.
constexpr u32 over_others = 1u << 31;

std::optional<ui::MarkView> view_of(CMapLocation& location, const CGameTask* const (&followed)[eTaskTypeCount])
{
    if (!Level().MapManager().Shows(location))
        return {};
    const CSE_ALifeDynamicObject* const object = location.ServerObject();
    if (!object)
        return {};

    ui::MarkView view;
    view.on_level = look_of(location, true);
    view.on_mini = look_of(location, false);

    view.level = location.GetLevelName();
    const bool here = view.level == Level().name();
    const bool seen = (!location.HiddenOffline() || object->m_bOnline) &&
        object->m_flags.test(CSE_ALifeObject::flVisibleForMap);
    if (!seen)
        view.on_level = {};
    if (!here && view.on_mini.pointer != ui::MarkLook::Nothing)
        view.way_out = way_out(*object);
    if (here ? !seen : !view.way_out)
        view.on_mini = {};
    if (view.on_level.spot == ui::MarkLook::Nothing && view.on_mini.spot == ui::MarkLook::Nothing)
        return {};

    view.id = mark_of(location.Id());
    view.object = location.ObjectID();
    view.of_task = Level().GameTaskManager().HasGameTask(location.Id(), true) != nullptr;
    view.order = location.Number() | (view.of_task ? over_others : 0);

    const Fvector position = location.GetPosition();
    view.at = place_on_map(position);
    view.heading = rounded_to(location.GetDirection().getH(), deg2rad(g_view->turned_by));
    if (const IGameObject* const viewer = Level().CurrentViewEntity(); viewer && here)
    {
        const float storey = g_view->storey;
        const float height = position.y - viewer->Position().y;
        view.storey = height > storey ? 1 : height < -storey ? -1 : 0;
    }

    for (const CGameTask* const task : followed)
    {
        if (!task)
            continue;
        const bool leads = const_cast<CGameTask*>(task)->LinkedMapLocation() == location.Id();
        view.followed |= leads;
        view.faint |= !leads && location.OwnerTask() == task->m_ID;
    }
    view.color = location.SpotColor();
    view.appeared = location.Appeared();
    if (const ALife::_TIME_ID now = Level().GetGameTime(); now < location.TimerFinish())
        view.timer = GetTimeAsString(location.TimerFinish() - now, InventoryUtilities::etpTimeToMinutes, ':', false);
    return view;
}

void write_map()
{
    ui::Map& map = ui::map();
    const IGameObject* const player = Level().CurrentEntity();
    if (!player)
    {
        map.marks.Clear();
        return;
    }
    const Fvector& stands = player->Position();
    map.player = {Level().name(), place_on_map(stands)};

    CMapManager& manager = Level().MapManager();
    map.looks = manager.Styles().Revision();

    const CGameTask* followed[eTaskTypeCount]{};
    for (const ETaskType type : {eTaskTypeStoryline, eTaskTypeAdditional})
        if (const CGameTask* const task = Level().GameTaskManager().ActiveTask(type);
            task && task->GetTaskState() == eTaskStateInProgress)
            followed[type] = task;

    xr_vector<ui::MarkView> marks;
    marks.reserve(manager.Locations().Size());
    for (CMapLocation& location : manager.Locations())
        if (std::optional<ui::MarkView> view = view_of(location, followed))
            marks.push_back(std::move(*view));
    std::ranges::stable_partition(marks, [](const ui::MarkView& mark) { return !mark.of_task; });
    map.marks.Set(std::move(marks));
}

// ---- the sheets
// Kept while the level is up: the sheets of all the levels are asked again by every map that is made.
xr_map<shared_str, ui::MapSheet> known_sheets;

ui::MapSheet read_sheet(const shared_str& name, const CInifile& ini, const pcstr section)
{
    ui::MapSheet sheet;
    sheet.name = name;
    sheet.texture = ini.read_if_exists<pcstr>(section, "texture", sources::g_level_picture->texture.c_str());
    if (ini.line_exist(name, "texture"))
        sheet.texture = ini.r_string(name, "texture");

    Fvector4 ground = ini.read_if_exists<Fvector4>(section, "bound_rect", sources::g_level_picture->bounds);
    ini.read_if_exists(ground, name, "bound_rect");
    sheet.ground.set(ground.x, ground.y, ground.z, ground.w);

    if (pGameIni->line_exist(name, "global_rect"))
    {
        const Fvector4 on_zone = pGameIni->r_fvector4(name, "global_rect");
        sheet.on_zone.set(on_zone.x, on_zone.y, on_zone.z, on_zone.w);
    }
    pGameIni->read_if_exists(sheet.zoom_most, name, "max_zoom");
    return sheet;
}

ui::MapSheet read_sheet_of_level(const shared_str& level)
{
    const auto read = [&](const CInifile& ini) {
        if (ini.section_exist("level_map"))
            return read_sheet(level, ini, "level_map");
        Msg("! default LevelMap used for level[%s]", level.c_str());
        return read_sheet(level, *pGameIni, "def_map");
    };
    if (level == Level().name())
        return read(*Level().pLevel);

    string_path file, path;
    strconcat(file, level.c_str(), DELIMITER "level.ltx");
    FS.update_path(path, "$game_levels$", file);
    return read(CInifile(path));
}

std::optional<ui::MapSheet> sheet_of(const shared_str& name)
{
    if (!name.size())
        return {};
    const auto found = known_sheets.find(name);
    if (found != known_sheets.end())
        return found->second;
    const bool whole = !xr_strcmp(name, ui::MapSheet::Zone);
    return known_sheets.emplace(name, whole ? read_sheet(name, *pGameIni, name.c_str()) : read_sheet_of_level(name))
        .first->second;
}

xr_vector<shared_str> levels_with_map()
{
    constexpr pcstr section = "level_maps_single";
    xr_vector<shared_str> levels;
    if (!pGameIni->section_exist(section))
        return levels;
    for (const auto& line : pGameIni->r_section(section).Data)
    {
        shared_str name = line.first;
        xr_strlwr(name);
        R_ASSERT2(pGameIni->section_exist(name), name.c_str());
        levels.push_back(name);
    }
    return levels;
}

// ---- what is told of a mark, and what is done with it
std::optional<ui::MapCard> card_of_mark(const ui::MarkId id)
{
    const CMapLocation* const location = find_location(id);
    if (!location || !location->HintEnabled())
        return {};
    if (const CGameTask* const task = Level().GameTaskManager().HasGameTask(location->Id(), true))
        return sources::card_of(*task);
    ui::MapCard card;
    card.words = StringTable().translate(location->GetHint());
    return card;
}

pcstr follow_mark(const ui::MarkId id)
{
    CGameTaskManager& tasks = Level().GameTaskManager();
    if (CGameTask* const task = tasks.HasGameTask(location_of(id), true))
        tasks.SetActiveTask(task);
    return nullptr;
}

pcstr fill_menu_of_mark(const ui::MarkId id, CUIPropertiesBox& box)
{
    CMapLocation* const location = find_location(id);
    luabind::functor<void> fill;
    if (location && GEnv.ScriptEngine->functor("pda.property_box_add_properties", fill))
        fill(&box, location->ObjectID(), location->GetLevelName().c_str(), location->GetHint());
    return nullptr;
}

pcstr choose_in_menu_of_mark(const ui::MarkId id, CUIPropertiesBox& box)
{
    luabind::functor<void> choose;
    const UINarrowCanvas screen(false); // for a window the script may open
    if (GEnv.ScriptEngine->functor("pda.property_box_clicked", choose))
        choose(&box, CScriptMapLocation(location_of(id)));
    return nullptr;
}

std::optional<shared_str> own_words_of_mark(const ui::MarkId id)
{
    const CMapLocation* const location = find_location(id);
    if (!location || !location->IsUserDefined())
        return {};
    return shared_str(location->GetHint());
}

pcstr rename_mark(const ui::MarkId id, const shared_str& words)
{
    if (CMapLocation* const location = find_location(id))
        location->SetHint(words);
    return nullptr;
}

pcstr remove_mark(const ui::MarkId id)
{
    Level().MapManager().RemoveMapLocation(location_of(id));
    return nullptr;
}
} // namespace

ui::MapCard sources::card_of(const SGameTaskObjective& step)
{
    ui::MapCard card;
    card.picture = step.m_icon_texture_name;
    card.name = ui::plain_words(step.m_Title);
    card.text = StringTable().translate(step.m_Description);
    card.received = InventoryUtilities::GetTimeAndDateAsString(step.m_ReceiveTime);
    if (step.m_ReceiveTime != step.m_TimeToComplete)
    {
        string256 period, left;
        InventoryUtilities::GetTimePeriodAsString(period, sizeof(period), Level().GetGameTime(), step.m_TimeToComplete);
        strconcat(left, StringTable().translate("ui_st_time_remains").c_str(), " ", period);
        card.left = left;
    }
    return card;
}

void sources::attach_map()
{
    ui::Map& map = ui::map();
    map.spots.Set([] { return &Level().MapSpots().Xml(); });
    map.node.Set([](const u16 number) {
        const MapSpotNode& node = Level().MapManager().Styles().Node(number);
        const ui::MarkWindow window = node.kind == MapSpotKind::Plain ? ui::MarkWindow::Plain :
            node.kind == MapSpotKind::MiniMap                         ? ui::MarkWindow::MiniMap :
                                                                        ui::MarkWindow::Complex;
        return ui::MarkNode{node.path, window};
    });
    map.levels.Set(levels_with_map);
    map.sheet.Set(sheet_of);
    map.card.Set(card_of_mark);
    map.follow.Set(follow_mark);
    map.fill_menu.Set(fill_menu_of_mark);
    map.menu_chosen.Set(choose_in_menu_of_mark);
    map.own_words.Set(own_words_of_mark);
    map.rename.Set(rename_mark);
    map.remove.Set(remove_mark);
    map.shown.Set([]() -> pcstr {
        InventoryUtilities::SendInfoToActor("ui_pda_map_local");
        return nullptr;
    });
    map.SetSource(write_map);
}

void sources::detach_map()
{
    ui::Map& map = ui::map();
    map.SetSource({});
    map.marks.Clear();
    map.spots.Set({});
    map.node.Set({});
    map.levels.Set({});
    map.sheet.Set({});
    map.card.Set({});
    map.follow.Set({});
    map.fill_menu.Set({});
    map.menu_chosen.Set({});
    map.own_words.Set({});
    map.rename.Set({});
    map.remove.Set({});
    map.shown.Set({});
    known_sheets.clear();
}
