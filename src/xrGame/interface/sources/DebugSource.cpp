// Copyright (c) 2026 Grizzly
// Released under the MIT licence, see License.txt
//
// The debug menu's side of the game: what dead_air_x64_debug_menu.script lists and does (docs/dead-air/DEBUG_MENU.md).

#include "StdAfx.h"
#include "interface/sources/SourceData.h"
#include "interface/sources/Sources.h"

#include "base/character_definitions.h"
#include "xrLocalization/StringTable.h"
#include "xrInterface/Model/Debug.h"
#include "xrScriptEngine/script_engine.hpp"

namespace sources
{
namespace
{
using luabind::object;

constexpr pcstr debug_script = "dead_air_x64_debug_menu";

struct DebugMenu
{
    int count_most;
    void Read(const Tuning::Section& in) { in(count_most, "count_most", 1); }
};
const Tuning::Table<DebugMenu> g_debug_menu{"engine_debug_menu"};

bool is_of(const object& value, int type) { return value.is_valid() && luabind::type(value) == type; }

xr_string string_at(const object& table, pcstr key)
{
    const object value = table[key];
    if (is_of(value, LUA_TSTRING))
        return luabind::object_cast<pcstr>(value);
    if (is_of(value, LUA_TNUMBER))
    {
        string64 text;
        xr_sprintf(text, "%g", luabind::object_cast<float>(value));
        return text;
    }
    return {};
}

// A caption is the id of a string or a text already in the code page of the interface.
xr_string words_at(const object& table, pcstr key)
{
    const xr_string given = string_at(table, key);
    xr_string shown = given;
    StringTable().TranslateIfId(given, shown);
    return shown;
}

float number_at(const object& table, pcstr key, float otherwise)
{
    const object value = table[key];
    return is_of(value, LUA_TNUMBER) ? luabind::object_cast<float>(value) : otherwise;
}

int integer_at(const object& table, pcstr key, int otherwise) { return iFloor(number_at(table, key, float(otherwise)) + 0.5f); }

std::optional<bool> flag_at(const object& table, pcstr key)
{
    const object value = table[key];
    if (!is_of(value, LUA_TBOOLEAN))
        return std::nullopt;
    return luabind::object_cast<bool>(value);
}

// The rows of a list of the script, up to its first hole.
template <class Take>
void each_of(const object& list, int type, Take&& take)
{
    if (!is_of(list, LUA_TTABLE))
        return;
    for (int i = 1;; ++i)
    {
        const object value = list[i];
        if (!is_of(value, type))
            return;
        take(value);
    }
}

template <class... Args>
object ask_script(pcstr function, const Args&... args)
{
    string128 name;
    xr_sprintf(name, "%s.%s", debug_script, function);
    luabind::functor<object> call;
    if (!GEnv.ScriptEngine->functor(name, call))
    {
        Msg("! [debug menu] %s is missing", name);
        return {};
    }
    try
    {
        return call(args...);
    }
    catch (...)
    {
        Msg("! [debug menu] %s failed", name);
        return {};
    }
}

// Whoever a spawn section makes: its one character, else the first that suits it.
shared_str face_of_section(pcstr section)
{
    if (!pSettings->section_exist(section) || !pSettings->line_exist(section, "character_profile"))
        return {};
    const ProfileDefinition* profile = profile_definitions().find(pSettings->r_string(section, "character_profile"));
    if (!profile)
        return {};
    if (profile->character.size())
    {
        const CharacterDefinition* one = character_definitions().find(profile->character);
        return one ? one->icon : shared_str{};
    }
    for (const CharacterDefinition& one : character_definitions())
        if (!one.no_random && one.kind == profile->kind && one.icon.size())
            return one.icon;
    return {};
}

// face: a described texture, or { file, x, y, w, h } of a sheet; person: a spawn section.
ui::DebugFace face_at(const object& table)
{
    ui::DebugFace face;
    if (const object given = table["face"]; is_of(given, LUA_TTABLE))
    {
        face.texture = string_at(given, "file").c_str();
        const float x = number_at(given, "x", 0.f), y = number_at(given, "y", 0.f);
        face.piece.set(x, y, x + number_at(given, "w", 0.f), y + number_at(given, "h", 0.f));
    }
    else if (is_of(given, LUA_TSTRING))
        face.texture = luabind::object_cast<pcstr>(given);
    else if (const xr_string section = string_at(table, "person"); !section.empty())
        face.texture = face_of_section(section.c_str());
    return face;
}

// place: { level, x, z }. The texture and the metres it covers are those the map of the PDA takes (CUICustomMap).
std::optional<ui::DebugCard::Place> place_at(const object& table)
{
    const object given = table["place"];
    if (!is_of(given, LUA_TTABLE))
        return std::nullopt;
    const xr_string level = string_at(given, "level");
    string_path name, path;
    strconcat(sizeof(name), name, level.c_str(), DELIMITER "level.ltx");
    if (level.empty() || !FS.exist(path, "$game_levels$", name))
        return std::nullopt;

    const CInifile description(path);
    if (!description.section_exist("level_map"))
        return std::nullopt;
    ui::DebugCard::Place place;
    place.texture = description.read_if_exists<pcstr>("level_map", "texture", g_level_picture->texture.c_str());
    Fvector4 bounds = description.read_if_exists<Fvector4>("level_map", "bound_rect", g_level_picture->bounds);
    description.read_if_exists(bounds, level.c_str(), "bound_rect");
    place.texture = description.read_if_exists<pcstr>(level.c_str(), "texture", place.texture.c_str());
    place.bounds.set(bounds.x, bounds.y, bounds.z, bounds.w);
    place.at.set(number_at(given, "x", 0.f), number_at(given, "z", 0.f));
    return place;
}

xr_vector<ui::DebugTab> debug_tabs()
{
    xr_vector<ui::DebugTab> tabs;
    each_of(ask_script("tabs"), LUA_TTABLE, [&](const object& given)
    { tabs.push_back({.id = string_at(given, "id"), .caption = words_at(given, "caption")}); });
    return tabs;
}

ui::DebugTable debug_table(const xr_string& tab)
{
    ui::DebugTable table;
    const object given = ask_script("build", tab.c_str());
    if (!is_of(given, LUA_TTABLE))
        return table;
    table.all = flag_at(given, "all").value_or(true);
    each_of(given["categories"], LUA_TSTRING, [&](const object& name)
    {
        const xr_string id = luabind::object_cast<pcstr>(name);
        xr_string& shown = table.categories.emplace_back(id);
        StringTable().TranslateIfId(id, shown);
    });
    each_of(given["entries"], LUA_TTABLE, [&](const object& entry)
    {
        ui::DebugRow& row = table.rows.emplace_back();
        row.name = words_at(entry, "name");
        row.section = string_at(entry, "sec");
        row.key = string_at(entry, "key");
        if (row.key.empty())
            row.key = row.section;
        row.badge = words_at(entry, "badge");
        row.note = words_at(entry, "note");
        row.item = string_at(entry, "icon").c_str();
        row.face = face_at(entry);
        row.sign = string_at(entry, "sign").c_str();
        row.on = flag_at(entry, "on");
        row.mark = flag_at(entry, "mark");
        row.now = flag_at(entry, "now").value_or(false);
        row.dead = flag_at(entry, "dead").value_or(false);
        row.category = u16(std::clamp(integer_at(entry, "cat", 0), 0, int(table.categories.size())));
    });
    return table;
}

ui::DebugCard debug_card(const xr_string& tab, const xr_string& key)
{
    ui::DebugCard card;
    const object given = ask_script("describe", tab.c_str(), key.c_str());
    if (!is_of(given, LUA_TTABLE))
        return card;
    card.title = words_at(given, "title");
    card.sub = words_at(given, "sub");
    card.ammo = string_at(given, "ammo");
    card.body = words_at(given, "body");
    card.state = words_at(given, "state");
    card.weight = number_at(given, "weight", 0.f);
    card.packs = integer_at(given, "packs", 0);
    card.item = string_at(given, "icon").c_str();
    card.face = face_at(given);
    card.place = place_at(given);
    each_of(given["things"], LUA_TTABLE, [&](const object& thing)
    { card.things.push_back({.section = string_at(thing, "sec").c_str(), .count = integer_at(thing, "count", 1)}); });

    size_t side = 0;
    each_of(given["choice"], LUA_TSTRING, [&](const object& words)
    {
        if (side == std::size(card.choice))
            return;
        const xr_string id = luabind::object_cast<pcstr>(words);
        xr_string& shown = card.choice[side++] = id;
        StringTable().TranslateIfId(id, shown);
    });
    card.choice_default = std::clamp(integer_at(given, "choice_default", 1) - 1, 0, 1);
    if (const object count = given["count"]; is_of(count, LUA_TTABLE))
    {
        card.counts = true;
        card.count_min = integer_at(count, "min", 1);
        card.count_max = std::max(integer_at(count, "max", g_debug_menu->count_most), card.count_min);
        card.count_default = std::clamp(integer_at(count, "default", 1), card.count_min, card.count_max);
        card.count_reset = integer_at(count, "reset", 0) != 0;
        card.count_step = integer_at(count, "step", 0);
    }
    each_of(given["quick"], LUA_TSTRING, [&](const object& words)
    {
        if (card.quick.size() == ui::debug_press::quick_most)
            return;
        const xr_string id = luabind::object_cast<pcstr>(words);
        xr_string& shown = card.quick.emplace_back(id);
        StringTable().TranslateIfId(id, shown);
    });
    card.quick_now = integer_at(given, "quick_now", 0) - 1;
    card.buttons[0] = words_at(given, "primary");
    card.buttons[1] = words_at(given, "second");
    card.buttons[2] = words_at(given, "third");
    return card;
}

ui::DebugAnswer debug_act(const xr_string& tab, const xr_string& key, int button, int count, int choice)
{
    static constexpr pcstr names[] = {"primary", "second", "third", "quick1", "quick2", "quick3", "quick4", "mark"};
    static_assert(std::size(names) == ui::debug_press::mark + 1);
    ui::DebugAnswer answer;
    const object given = ask_script("act", tab.c_str(), key.c_str(), names[button], count, choice + 1);
    if (is_of(given, LUA_TTABLE))
    {
        answer.said = words_at(given, "msg");
        answer.rebuild = flag_at(given, "rebuild").value_or(false);
        answer.close = flag_at(given, "close").value_or(false);
        answer.failed = flag_at(given, "failed").value_or(false);
    }
    else if (is_of(given, LUA_TSTRING))
    {
        const xr_string id = luabind::object_cast<pcstr>(given);
        answer.said = id;
        StringTable().TranslateIfId(id, answer.said);
        answer.failed = id == "st_dbg_failed";
    }
    else
    {
        answer.said = StringTable().translate("st_dbg_failed").c_str();
        answer.failed = true;
    }
    return answer;
}
} // namespace

void attach_debug()
{
    ui::Debug& debug = ui::debug();
    debug.tabs.Set(debug_tabs);
    debug.build.Set(debug_table);
    debug.describe.Set(debug_card);
    debug.act.Set(debug_act);
}

void detach_debug()
{
    ui::Debug& debug = ui::debug();
    debug.tabs.Set({});
    debug.build.Set({});
    debug.describe.Set({});
    debug.act.Set({});
}
} // namespace sources
