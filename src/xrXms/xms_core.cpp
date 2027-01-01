// Copyright (c) 2026 Grizzly
// Released under the MIT licence, see License.txt

#include "stdafx.h"

#include "xms_core.h"
#include "xms_assets.h"
#include "xms_catalog.h"
#include "xms_names.h"
#include "xrCore/DiskFiles.h"
#include "xrCore/LocatorAPI.h"
#include "xrCore/Platform/System.h"
#include "xrCore/Tuning.h"
#include "xrNet/Text.h"


#include <algorithm>
#include <format>
#include <mutex>
#include <optional>
#include <ranges>
#include <string_view>

#include "xrCommon/xr_fnv.h"
#include "xrCommon/xr_unordered_map.h"
#include "xrCommon/xr_string.h"

namespace XMS
{
namespace
{
// What a walk of a module folder passes by: hidden and system entries, Thumbs.db, which the
// engine's own file system skips too, desktop.ini and every dot-name. A module that is a git
// working copy - or a junction into the author's - must not mount, list or be slowed down by its .git.
bool tooling_entry(const Platform::FolderEntry& entry)
{
    return entry.hidden || entry.system || entry.name.starts_with('.') || !xr_stricmp(entry.name.c_str(), "Thumbs.db") ||
        !xr_stricmp(entry.name.c_str(), "desktop.ini");
}

struct Overlay
{
    xr_string vpath; // registered (virtual) lowercase path
    xr_string phys;  // physical location inside the module
    u32 size{0};
    u32 modif{0};
    u16 layer{0};
};

struct SpawnRangeRec
{
    u32 base{0};
    u32 size{0};
    u32 next{0}; // next free absolute id
};

struct State
{
    bool initialized{false};
    bool active{false};
    bool ltx_merge{false};
    xr_vector<Module> modules;
    xr_vector<Overlay> overlays;
    xr_vector<ConflictRow> conflicts; // under conflicts_lock: configs are read on several threads
    std::mutex conflicts_lock;
    // interned CLocatorAPI file name pointer -> overlay index
    xr_unordered_map<const void*, size_t> redirect;
    // persistent registry
    xr_unordered_map<xr_string, u16> ns_by_id;
    xr_unordered_map<xr_string, SpawnRangeRec> range_by_id;
    xr_unordered_map<xr_string, xr_unordered_map<xr_string, u32>> keys_by_id;
    xr_unordered_map<xr_string, u8> level_id_by_name;
    bool registry_dirty{false};
    string_path registry_path{};
    string_path report_path{};
    xr_string staged_root; // modules\.staged\ with a trailing delimiter, empty until the FS is up
    u32 composition_hash{0};
    // game modes active for the current session
    xr_vector<xr_string> active_modes;
    xr_string active_modes_csv;
    MaterialResolver material_resolver{nullptr};
    // sections of the system config a module made, with its layer; a section a module only
    // changed is not here
    xr_unordered_map<shared_str, u16, std::hash<shared_str>> section_origin;
};

State& st()
{
    static State state;
    return state;
}

// The configs this thread is reading now, the innermost last. A model reads its own beside the game's thread.
struct ReadConfig
{
    u16 layer;
    pcstr file; // the caller's string, for log lines
};
thread_local xr_vector<ReadConfig> reading;

// configs\engine\module_screens.ltx: what a manifest leaves unsaid. The manifests are read before the tables are, so a value
// that is not there stays 0 and is asked for when it is used.
struct UsualScreen
{
    float weather_hours;

    void Read(const Tuning::Section& in) { in(weather_hours, "weather_hours", 0.05f); }
};
const Tuning::Table<UsualScreen> g_usual_screen{"engine_module_screens"};

struct UsualCursor
{
    float size;

    void Read(const Tuning::Section& in) { in(size, "size", 1.f); }
};
const Tuning::Table<UsualCursor> g_usual_cursor{"engine_module_cursor"};

constexpr u32 kSpawnRangeFloor = 32768; // above the vanilla all.spawn id top
constexpr u32 kSpawnIdCeiling = 65000;  // headroom below the 0xFFFF invalid marker
// mirrors the TU-local constant in LocatorAPI.cpp
constexpr size_t kStandardVfs = std::numeric_limits<size_t>::max();

void split_list(pcstr value, xr_vector<xr_string>& out)
{
    // comma separated, entries trimmed, version constraints after a space are dropped; a module's own
    // value has no limit of length, so no fixed buffer
    if (!value)
        return;
    const std::string_view all(value);
    size_t at = 0;
    while (at <= all.size())
    {
        size_t comma = all.find(',', at);
        if (comma == std::string_view::npos)
            comma = all.size();
        std::string_view item = Net::Trim(all.substr(at, comma - at));
        // strip a version constraint ("mod.id >=1.0" / "mod.id = *")
        if (const size_t space = item.find(' '); space != std::string_view::npos)
            item = item.substr(0, space);
        if (!item.empty())
            out.emplace_back(item.data(), item.size());
        at = comma + 1;
    }
}

// ---- tiny standalone ini reader (manifests must not depend on CInifile) ----

// A file that holds anything, ended with a zero.
struct RawFile
{
    xr_string text;
    pstr data{};
    size_t size{};
};

bool read_raw(pcstr path, RawFile& out)
{
    if (ReadDiskFile(path, out.text) != DiskRead::Done || out.text.empty())
        return false;
    out.data = out.text.data();
    out.size = out.text.size();
    return true;
}

// First ';' that starts a comment. With `quoted` a ';' between double quotes is text: a
// manifest description is prose, and prose has semicolons.
char* find_comment(char* line, bool quoted)
{
    if (!quoted)
        return strchr(line, ';');
    bool inside = false;
    for (char* c = line; *c; ++c)
    {
        if (inside && *c == '\\' && c[1])
            ++c;
        else if (*c == '"')
            inside = !inside;
        else if (*c == ';' && !inside)
            return c;
    }
    return nullptr;
}

// callback(section, key, value). `quoted_values` is for manifests only: every other file this
// reads (.xspawn, registries, overlay lists) keeps the comment rule it shipped with.
template <typename Callback>
void parse_plain_ini(char* text, const Callback& cb, bool quoted_values = false)
{
    string256 section = "";
    for (char* line = text; line && *line;)
    {
        char* next = strchr(line, '\n');
        if (next)
            *next++ = 0;
        if (char* cr = strchr(line, '\r'))
            *cr = 0;
        while (*line == ' ' || *line == '\t')
            ++line;
        if (char* comment = find_comment(line, quoted_values))
            *comment = 0;
        if (line[0] == '[')
        {
            if (char* close = strchr(line, ']'))
            {
                *close = 0;
                xr_strcpy(section, line + 1);
                xr_strlwr(section);
            }
        }
        else if (char* eq = strchr(line, '='))
        {
            *eq = 0;
            char* key = line;
            char* key_end = key + xr_strlen(key);
            while (key_end > key && (key_end[-1] == ' ' || key_end[-1] == '\t'))
                *--key_end = 0;
            char* value = eq + 1;
            while (*value == ' ' || *value == '\t')
                ++value;
            char* val_end = value + xr_strlen(value);
            while (val_end > value && (val_end[-1] == ' ' || val_end[-1] == '\t'))
                *--val_end = 0;
            if (*key)
                cb(section, key, value);
        }
        line = next;
    }
}

// ---- persistent registry ---------------------------------------------------

void load_registry()
{
    State& s = st();
    RawFile raw;
    if (!read_raw(s.registry_path, raw))
        return;
    parse_plain_ini(raw.data, [&s](pcstr section, pcstr key, pcstr value)
    {
        if (0 == xr_strcmp(section, "ns"))
        {
            // a hand-edited value inside the reserved range is dropped and
            // the module simply gets a fresh one
            const u16 ns = u16(atoi(value));
            if (ns < kReservedNsBase)
                s.ns_by_id[key] = ns;
        }
        else if (0 == xr_strcmp(section, "spawn_range"))
        {
            SpawnRangeRec rec;
            if (3 == scan(value, rec.base, ',', rec.size, ',', rec.next))
                s.range_by_id[key] = rec;
        }
        else if (0 == xr_strcmp(section, "level_ids"))
        {
            s.level_id_by_name[key] = u8(atoi(value));
        }
        else if (0 == strncmp(section, "spawn_keys.", 11))
        {
            s.keys_by_id[section + 11][key] = u32(atoi(value));
        }
    });
}

void save_registry()
{
    State& s = st();
    if (!s.registry_dirty || !s.registry_path[0])
        return;
    std::string text = "; XMS persistent id registry. Machine-written, do not edit.\n[ns]\n";
    const auto add = [out = std::back_inserter(text)]<typename... Args>(const std::format_string<Args...> line, Args&&... args) {
        std::format_to(out, line, std::forward<Args>(args)...);
    };
    for (const auto& [id, ns] : s.ns_by_id)
        add("{} = {}\n", id.c_str(), u32(ns));
    add("\n[spawn_range]\n");
    for (const auto& [id, rec] : s.range_by_id)
        add("{} = {},{},{}\n", id.c_str(), rec.base, rec.size, rec.next);
    add("\n[level_ids]\n");
    for (const auto& [name, id] : s.level_id_by_name)
        add("{} = {}\n", name.c_str(), u32(id));
    for (const auto& [id, keys] : s.keys_by_id)
    {
        add("\n[spawn_keys.{}]\n", id.c_str());
        for (const auto& [key, value] : keys)
            add("{} = {}\n", key.c_str(), value);
    }
    if (const std::error_code error = Platform::replace_file(DiskName(s.registry_path), Platform::bytes_of(text), true))
    {
        Msg("! XMS: cannot write registry [%s]: %s", s.registry_path, Platform::error_text(error.value()).c_str());
        return;
    }
    s.registry_dirty = false;
}

// 0 when the id space below kReservedNsBase is used up
u16 acquire_ns(const xr_string& id)
{
    State& s = st();
    if (const auto it = s.ns_by_id.find(id); it != s.ns_by_id.end())
        return it->second;
    u32 candidate = 1;
    for (const auto& [_, ns] : s.ns_by_id)
        candidate = std::max<u32>(candidate, u32(ns) + 1);
    if (candidate >= kReservedNsBase)
        return 0;
    s.ns_by_id[id] = u16(candidate);
    s.registry_dirty = true;
    return u16(candidate);
}

// ---- discovery -------------------------------------------------------------

// Display text of a manifest: "..." is unwrapped and \n \" \\ are resolved inside it. A value
// without the quotes is taken as written, so a name like C:\new stays what the author typed.
xr_string display_text(pcstr value)
{
    const size_t length = xr_strlen(value);
    if (length < 2 || value[0] != '"' || value[length - 1] != '"')
        return value;
    xr_string out;
    out.reserve(length);
    for (size_t i = 1; i + 1 < length; ++i)
    {
        if (value[i] == '\\' && i + 2 < length)
        {
            const char next = value[i + 1];
            if (next == 'n' || next == '"' || next == '\\')
            {
                out += next == 'n' ? '\n' : next;
                ++i;
                continue;
            }
        }
        out += value[i];
    }
    return out;
}

bool normalize_rel_path(xr_string& p);

// The command of that name, made on first mention: its [command.<name>] section may come
// before or after the [commands] line. Section names arrive lowercased, so the match ignores case.
ModuleCommand& command_entry(Module& m, pcstr name)
{
    for (ModuleCommand& c : m.commands)
        if (0 == xr_stricmp(c.name.c_str(), name))
            return c;
    ModuleCommand& c = m.commands.emplace_back();
    c.name = name;
    return c;
}

// ---- [screens], [screen.<id>], [track.<id>] ---------------------------------------------------

u32 surface_mask(pcstr value)
{
    xr_vector<xr_string> names;
    split_list(xr_lowered(value).c_str(), names);
    u32 mask = 0;
    for (const xr_string& name : names)
    {
        if (name == "loading")
            mask |= 1u << ScreenLoading;
        else if (name == "menu")
            mask |= 1u << ScreenMenu;
        else if (name == "pause")
            mask |= 1u << ScreenPause;
    }
    return mask;
}

float number_of(pcstr value, float fallback, float lo, float hi)
{
    char* end = nullptr;
    const float number = float(strtod(value, &end));
    return end == value ? fallback : std::clamp(number, lo, hi);
}

bool switched_on(pcstr value)
{
    return 0 == xr_stricmp(value, "true") || 0 == xr_stricmp(value, "1") || 0 == xr_stricmp(value, "yes") || 0 == xr_stricmp(value, "on");
}

void parse_screens_key(ScreensRules& s, pcstr key, pcstr value)
{
    const bool only = 0 == xr_stricmp(value, "only");
    const bool next = 0 == xr_stricmp(value, "next");
    static constexpr pcstr surfaces[ScreenSurfaceCount] = { "loading", "menu", "pause" };
    for (u32 i = 0; i < ScreenSurfaceCount; ++i)
    {
        const size_t len = xr_strlen(surfaces[i]);
        if (strncmp(key, surfaces[i], len) || key[len] != '_')
            continue;
        pcstr what = key + len + 1;
        u8 stated = 0;
        if (0 == xr_strcmp(what, "screens"))
            s.only_screens[i] = only, stated = 1;
        else if (0 == xr_strcmp(what, "music"))
            s.only_music[i] = only, stated = 2;
        else if (0 == xr_strcmp(what, "music_end"))
            s.next_track[i] = next, stated = 4;
        if (i == ScreenPause)
            s.pause_stated |= stated;
    }
}

// `12-20..01-14, 03-08`: ranges of month-day, a single day standing for itself
void parse_dates(pcstr value, xr_vector<std::pair<u16, u16>>& dates)
{
    dates.clear();
    xr_vector<xr_string> parts;
    split_list(value, parts);
    const auto day = [](pcstr text, u16& out) {
        int month = 0, d = 0;
        if (2 != scan(text, month, '-', d) || month < 1 || month > 12 || d < 1 || d > 31)
            return false;
        out = u16(month * 100 + d);
        return true;
    };
    for (const xr_string& part : parts)
    {
        const size_t dots = part.find("..");
        u16 from = 0, to = 0;
        const bool ok = dots == xr_string::npos ? day(part.c_str(), from) && (to = from, true) :
            day(part.substr(0, dots).c_str(), from) && day(part.c_str() + dots + 2, to);
        if (ok)
            dates.emplace_back(from, to);
        else
            Msg("! XMS: [%s] is not a day or a range of days (MM-DD..MM-DD)", part.c_str());
    }
    // days that are stated and none of which reads are no day: such a screen is never shown, not every day
    if (dates.empty() && !parts.empty())
        dates.emplace_back(u16(0), u16(0));
}

// `layer` starts a new layer and the layer keys after it are that layer's, the way [provides_mode] pairs its lines
void parse_screen_key(ScreenDecl& d, pcstr key, pcstr value)
{
    if (0 == xr_strcmp(key, "layer"))
        d.layers.emplace_back().file = value;
    else if (0 == xr_strcmp(key, "show"))
        d.show = surface_mask(value);
    else if (0 == xr_strcmp(key, "levels"))
        split_list(xr_lowered(value).c_str(), d.levels);
    else if (0 == xr_strcmp(key, "modes"))
        split_list(xr_lowered(value).c_str(), d.modes);
    else if (0 == xr_strcmp(key, "weight"))
        d.weight = number_of(value, 1.f, 0.f, 1000.f);
    else if (0 == xr_strcmp(key, "important"))
        d.important = switched_on(value);
    else if (0 == xr_strcmp(key, "dates"))
        parse_dates(value, d.dates);
    else if (0 == xr_strcmp(key, "game_frame"))
        d.game_frame = switched_on(value);
    else if (0 == xr_strcmp(key, "game_frame_blur"))
        d.game_frame_blur = number_of(value, 1.f, 0.f, 1.f);
    else if (0 == xr_strcmp(key, "world"))
        d.world = xr_lowered(value);
    else if (0 == xr_strcmp(key, "camera"))
        d.camera = value;
    else if (0 == xr_strcmp(key, "weather"))
        split_list(value, d.weathers);
    else if (0 == xr_strcmp(key, "weather_hours"))
        d.weather_hours = number_of(value, 0.f, 0.05f, 240.f);
    else if (0 == xr_strcmp(key, "weather_engine"))
        d.weather_engine = 0 == xr_stricmp(value, "atmosfear") ? 0 : 0 == xr_stricmp(value, "climate") ? 1 : -1;
    else if (0 == xr_strcmp(key, "weather_order"))
        d.weather_shuffle = 0 == xr_stricmp(value, "shuffle");
    else if (0 == xr_strcmp(key, "clock"))
        d.clock_runs = 0 != xr_stricmp(value, "stop");
    else if (0 == xr_strcmp(key, "clock_speed"))
        d.clock_speed = number_of(value, 1.f, 0.01f, 1000.f);
    else if (0 == xr_strcmp(key, "days"))
        d.days_run = 0 == xr_stricmp(value, "run");
    else if (0 == xr_strcmp(key, "date"))
    {
        static constexpr int before[12] = {0, 31, 59, 90, 120, 151, 181, 212, 243, 273, 304, 334};
        static constexpr int length[12] = {31, 28, 31, 30, 31, 30, 31, 31, 30, 31, 30, 31};
        int month = 0, day = 0;
        d.date = ScreenDecl::DatePlayer;
        d.date_day = -1;
        if (!value[0] || 0 == xr_stricmp(value, "player"))
            ;
        else if (0 == xr_stricmp(value, "computer"))
            d.date = ScreenDecl::DateComputer;
        else if (2 == scan(value, month, '-', day) && month >= 1 && month <= 12 && day >= 1 && day <= length[month - 1])
        {
            d.date = ScreenDecl::DateFixed;
            d.date_day = s16(before[month - 1] + day - 1);
        }
        else
            Msg("! XMS: [%s] is no date of a world (player, computer or MM-DD)", value);
    }
    else if (0 == xr_strcmp(key, "time"))
    {
        int hours = 0, minutes = 0;
        if (value[0] && 2 == scan(value, hours, ':', minutes) && hours >= 0 && hours < 24 && minutes >= 0 && minutes < 60)
            d.time = hours * 60 + minutes;
        else
        {
            d.time = -1;
            if (value[0])
                Msg("! XMS: [%s] is no time of day (HH:MM)", value);
        }
    }
    else if (0 == xr_strcmp(key, "music"))
    {
        d.tracks.clear();
        if (0 == xr_stricmp(value, "any") || !value[0])
            d.music = ScreenDecl::MusicAny;
        else if (0 == xr_stricmp(value, "none"))
            d.music = ScreenDecl::MusicNone;
        else if (0 == xr_stricmp(value, "video"))
            d.music = ScreenDecl::MusicVideo;
        else
        {
            d.music = ScreenDecl::MusicTracks;
            split_list(xr_lowered(value).c_str(), d.tracks);
        }
    }
    else if (0 == xr_strcmp(key, "playlists"))
    {
        d.playlists.clear();
        split_list(xr_lowered(value).c_str(), d.playlists);
    }
    else if (0 == xr_strcmp(key, "hide"))
    {
        xr_vector<xr_string> names;
        split_list(xr_lowered(value).c_str(), names);
        d.hide = 0;
        for (const xr_string& name : names)
        {
            if (name == "bar")
                d.hide |= ScreenHideBar;
            else if (name == "percent")
                d.hide |= ScreenHidePercent;
            else if (name == "stage")
                d.hide |= ScreenHideStage;
            else if (name == "tip")
                d.hide |= ScreenHideTip;
        }
    }
    else if (!d.layers.empty())
    {
        ScreenLayer& layer = d.layers.back();
        if (0 == xr_strcmp(key, "fit"))
            layer.fit = 0 == xr_stricmp(value, "contain") ? ScreenLayer::Contain :
                0 == xr_stricmp(value, "stretch") ? ScreenLayer::Stretch : ScreenLayer::Cover;
        else if (0 == xr_strcmp(key, "opacity"))
            layer.opacity = number_of(value, 1.f, 0.f, 1.f);
        else if (0 == xr_strcmp(key, "rect"))
            scan(value, layer.x, layer.y, layer.w, layer.h);
        else if (0 == xr_strcmp(key, "texture"))
            layer.base_file = value;
        else if (0 == xr_strcmp(key, "sound"))
            layer.sound = !(0 == xr_stricmp(value, "false") || 0 == xr_stricmp(value, "0") || 0 == xr_stricmp(value, "no") ||
                0 == xr_stricmp(value, "off"));
    }
}

void parse_cursor_key(CursorDecl& c, pcstr key, pcstr value)
{
    if (0 == xr_strcmp(key, "file"))
        c.picture.file = value;
    else if (0 == xr_strcmp(key, "texture"))
        c.picture.base_file = value;
    else if (0 == xr_strcmp(key, "size"))
        c.size = number_of(value, 0.f, 1.f, 100.f);
    else if (0 == xr_strcmp(key, "point"))
        scan(value, c.point_x, c.point_y);
}

void parse_track_key(TrackDecl& t, pcstr key, pcstr value)
{
    if (0 == xr_strcmp(key, "file"))
        t.file = value;
    else if (0 == xr_strcmp(key, "play"))
    {
        t.play = surface_mask(value);
        xr_vector<xr_string> names;
        split_list(xr_lowered(value).c_str(), names);
        t.radio = std::find(names.begin(), names.end(), "radio") != names.end();
    }
    else if (0 == xr_strcmp(key, "weight"))
        t.weight = number_of(value, 1.f, 0.f, 1000.f);
    else if (0 == xr_strcmp(key, "volume"))
        t.volume = number_of(value, 1.f, 0.f, 1.f);
    else if (0 == xr_strcmp(key, "sound"))
        t.sound = value;
    else if (0 == xr_strcmp(key, "copyrighted") || 0 == xr_strcmp(key, "streamer"))
        t.stray_rights = true;
}

void parse_playlist_key(PlaylistDecl& p, pcstr key, pcstr value)
{
    if (0 == xr_strcmp(key, "title"))
        p.title = display_text(value);
    else if (0 == xr_strcmp(key, "tracks"))
    {
        p.tracks.clear();
        split_list(xr_lowered(value).c_str(), p.tracks);
    }
    else if (0 == xr_strcmp(key, "order"))
        p.shuffle = 0 != xr_stricmp(value, "list");
    else if (0 == xr_strcmp(key, "play"))
    {
        p.play = surface_mask(value);
        xr_vector<xr_string> names;
        split_list(xr_lowered(value).c_str(), names);
        p.radio = std::find(names.begin(), names.end(), "radio") != names.end();
    }
}

template <typename Entry>
Entry& entry_of(xr_vector<Entry>& list, pcstr id)
{
    for (Entry& e : list)
        if (e.id == id)
            return e;
    Entry& e = list.emplace_back();
    e.id = id;
    return e;
}

bool plain_id(const xr_string& id)
{
    return !id.empty() && std::all_of(id.begin(), id.end(), [](char c) { return (c >= 'a' && c <= 'z') || (c >= '0' && c <= '9') || c == '_'; });
}

xr_string extension_of(const xr_string& file)
{
    const size_t dot = file.rfind('.');
    const size_t slash = file.rfind('\\');
    return dot == xr_string::npos || (slash != xr_string::npos && dot < slash) ? xr_string() : xr_lowered(file.c_str() + dot);
}

bool is_screen_texture(const xr_string& ext)
{
    static constexpr pcstr known[] = { ".dds", ".seq", ".gif", ".mp4", ".webm", ".wmv", ".ogm" };
    return std::any_of(std::begin(known), std::end(known), [&](pcstr e) { return ext == e; });
}

// Everything a screen shows is mounted under a name of its own: the module keeps any folder layout it likes, and two
// modules with a "night.mp4" each cannot meet. A shader keeps its own name - the .s says which .ps it runs.
void finish_screens(Module& m)
{
    ScreensRules& s = m.screens;
    xr_string folder = m.id;
    std::replace(folder.begin(), folder.end(), '.', '_');

    const auto mount = [&](const xr_string& virt, const xr_string& file) { m.vfs_maps.push_back({ xr_lowered(virt.c_str()), file }); };
    const auto refused = [&](pcstr what, const xr_string& file) {
        Msg("! XMS: module [%s] %s ignored - [%s] is not a path inside the module", m.id.c_str(), what, file.c_str());
    };

    const auto mount_picture = [&](ScreenLayer& layer, const xr_string& name, pcstr what, bool pages) {
        if (layer.file.empty())
            return;
        if (!normalize_rel_path(layer.file))
        {
            refused(what, layer.file);
            layer.file.clear();
            return;
        }
        const xr_string virt = "xms_screens\\" + folder + "\\" + name;
        const xr_string ext = extension_of(layer.file);
        if (is_screen_texture(ext))
        {
            layer.kind = ScreenLayer::Texture;
            layer.name = virt;
            mount("textures\\" + layer.name + ext, layer.file);
        }
        else if (ext == ".s" || ext == ".ps")
        {
            const xr_string stem = layer.file.substr(0, layer.file.size() - ext.size());
            const size_t slash = stem.rfind('\\');
            layer.kind = ScreenLayer::Shader;
            layer.name = xr_lowered(slash == xr_string::npos ? stem.c_str() : stem.c_str() + slash + 1);
            if (0 != xr_strnicmp(stem.c_str(), "gamedata\\shaders\\r3\\", 20))
            {
                mount("shaders\\r3\\" + layer.name + ".s", stem + ".s");
                mount("shaders\\r3\\" + layer.name + ".ps", stem + ".ps");
            }
            if (layer.base_file.empty())
                return;
            const xr_string base_ext = extension_of(layer.base_file);
            if (normalize_rel_path(layer.base_file) && is_screen_texture(base_ext))
            {
                layer.base = virt + "_base";
                mount("textures\\" + layer.base + base_ext, layer.base_file);
            }
            else
                refused("shader texture", layer.base_file);
        }
        else if (pages && (ext == ".html" || ext == ".htm"))
            layer.kind = ScreenLayer::Page;
        else
            Msg("! XMS: module [%s] %s [%s] ignored - the game does not know this kind of file", m.id.c_str(), what, layer.file.c_str());
    };

    // A manifest of before the pause menu had keys of its own spoke of both menus with its menu_* keys.
    if (!(s.pause_stated & 1))
        s.only_screens[ScreenPause] = s.only_screens[ScreenMenu];
    if (!(s.pause_stated & 2))
        s.only_music[ScreenPause] = s.only_music[ScreenMenu];
    if (!(s.pause_stated & 4))
        s.next_track[ScreenPause] = s.next_track[ScreenMenu];

    for (size_t i = s.screens.size(); i-- > 0;)
    {
        if (!plain_id(s.screens[i].id))
        {
            Msg("! XMS: module [%s] screen [%s] ignored - an id takes a-z, 0-9 and _", m.id.c_str(), s.screens[i].id.c_str());
            s.screens.erase(s.screens.begin() + i);
            continue;
        }
        ScreenDecl& d = s.screens[i];
        // A level is drawn under the main menu alone: the loading screen loads the next level, and a pause menu
        // stands over the game's.
        if (!d.world.empty())
        {
            if (!plain_id(d.world))
            {
                Msg("! XMS: module [%s] screen [%s]: [%s] is no level name, the screen stands on none", m.id.c_str(),
                    d.id.c_str(), d.world.c_str());
                d.world.clear();
            }
            else if (d.show & ~(1u << ScreenMenu))
            {
                Msg("* XMS: module [%s] screen [%s] stands on a level: it shows on the main menu only", m.id.c_str(),
                    d.id.c_str());
                d.show = 1u << ScreenMenu;
            }
        }
        // The game's frame is there only while a game is paused.
        if (d.game_frame && !d.world.empty())
        {
            Msg("! XMS: module [%s] screen [%s] stands on a level: the game's frame is the pause menu's, it is left out",
                m.id.c_str(), d.id.c_str());
            d.game_frame = false;
        }
        else if (d.game_frame && d.show & ~(1u << ScreenPause))
        {
            Msg("* XMS: module [%s] screen [%s] stands on the game's frame: it shows on the pause menu only", m.id.c_str(),
                d.id.c_str());
            d.show = 1u << ScreenPause;
        }
        u32 n = 0;
        for (ScreenLayer& layer : d.layers)
        {
            const u32 index = n++;
            mount_picture(layer, d.id + "_" + xr_string(std::to_string(index).c_str()), "screen layer", true);
        }
    }
    mount_picture(m.cursor.picture, "cursor", "cursor", false);

    for (size_t i = s.tracks.size(); i-- > 0;)
    {
        TrackDecl& t = s.tracks[i];
        if (t.stray_rights)
            Msg("! XMS: module [%s] track [%s]: copyrighted and streamer are no keys of a track - the mark belongs in "
                "the sound's description (.sndasset)", m.id.c_str(), t.id.c_str());
        // `sound`: a sound of the game or of the module, played under its own name - nothing is mounted
        if (!t.sound.empty())
        {
            if (!t.file.empty())
                Msg("! XMS: module [%s] track [%s] names a file and a sound - the sound plays", m.id.c_str(),
                    t.id.c_str());
            t.file.clear();
            xr_string sound = xr_lowered(t.sound.c_str());
            if (extension_of(sound) == ".ogg")
                sound.resize(sound.size() - 4);
            if (!plain_id(t.id) || !normalize_rel_path(sound))
            {
                Msg("! XMS: module [%s] track [%s] ignored - it needs an id of a-z, 0-9 and _, and a sound name "
                    "under sounds", m.id.c_str(), t.id.c_str());
                s.tracks.erase(s.tracks.begin() + i);
                continue;
            }
            t.sound = t.name = sound;
            continue;
        }
        if (!plain_id(t.id) || !normalize_rel_path(t.file) || extension_of(t.file) != ".ogg")
        {
            Msg("! XMS: module [%s] track [%s] ignored - it needs an id of a-z, 0-9 and _, and an .ogg inside the module", m.id.c_str(), t.id.c_str());
            s.tracks.erase(s.tracks.begin() + i);
            continue;
        }
        t.name = "xms_screens\\" + folder + "\\" + t.id;
        mount("sounds\\" + t.name + ".ogg", t.file);
    }

    // The radio plays a track as a sound, like any sound a script names: a track whose `play` says radio and every
    // track a playlist names. A `sound` track is that sound; a file of the module is mounted under a name of its own.
    const auto track_of = [&](const xr_string& id) -> TrackDecl* {
        const auto it = std::find_if(s.tracks.begin(), s.tracks.end(), [&](const TrackDecl& t) { return t.id == id; });
        return it == s.tracks.end() ? nullptr : &*it;
    };
    const auto on_radio = [&](TrackDecl& t) {
        if (!t.radio_name.empty())
            return;
        if (!t.sound.empty())
        {
            t.radio_name = t.sound;
            return;
        }
        t.radio_name = "xms_radio\\" + folder + "\\" + t.id;
        mount("sounds\\" + t.radio_name + ".ogg", t.file);
    };
    for (size_t i = s.playlists.size(); i-- > 0;)
    {
        PlaylistDecl& p = s.playlists[i];
        if (!plain_id(p.id))
        {
            Msg("! XMS: module [%s] playlist [%s] ignored - an id takes a-z, 0-9 and _", m.id.c_str(), p.id.c_str());
            s.playlists.erase(s.playlists.begin() + i);
            continue;
        }
        if (p.title.empty())
            p.title = p.id;
        for (size_t k = p.tracks.size(); k-- > 0;)
        {
            if (TrackDecl* t = track_of(p.tracks[k]))
                on_radio(*t);
            else
            {
                Msg("! XMS: module [%s] playlist [%s]: track [%s] left out - the module has no such track",
                    m.id.c_str(), p.id.c_str(), p.tracks[k].c_str());
                p.tracks.erase(p.tracks.begin() + k);
            }
        }
    }
    for (TrackDecl& t : s.tracks)
        if (t.radio)
            on_radio(t);
}

void parse_manifest(Module& m, char* text)
{
    // a BOM in front of "[module]" would hide the section header
    if (u8(text[0]) == 0xEF && u8(text[1]) == 0xBB && u8(text[2]) == 0xBF)
        text += 3;

    xr_string website, github, pda_layout, thumbnail;
    xr_string links[LinkKinds];
    parse_plain_ini(text, [&](pcstr section, pcstr key, pcstr value)
    {
        if (0 == xr_strcmp(section, "links"))
        {
            for (size_t kind = 0; kind != LinkKinds; ++kind)
                if (LinkKind(kind) != LinkKind::GitHub && 0 == xr_strcmp(key, LinkKey(LinkKind(kind))))
                    links[kind] = value;
        }
        if (0 == xr_strcmp(section, "module"))
        {
            if (0 == xr_strcmp(key, "id"))
                m.id = xr_lowered(value);
            else if (0 == xr_strcmp(key, "name"))
                m.name = display_text(value);
            else if (0 == xr_strcmp(key, "version"))
                m.version = value;
            else if (0 == xr_strcmp(key, "mode"))
            {
                m.mode = xr_lowered(value);
                m.modes.clear();
                split_list(m.mode.c_str(), m.modes);
            }
            else if (0 == xr_strcmp(key, "author"))
                m.author = display_text(value);
            else if (0 == xr_strcmp(key, "description"))
                m.description = display_text(value);
            else if (0 == xr_strcmp(key, "website"))
                website = value;
            else if (0 == xr_strcmp(key, "thumbnail"))
                thumbnail = value;
            else if (0 == xr_strcmp(key, "tags"))
                m.tags = xr_lowered(value);
            else if (0 == xr_strcmp(key, "disable_game_updates"))
                m.disable_game_updates = 0 == xr_stricmp(value, "true") || 0 == xr_stricmp(value, "1");
        }
        else if (0 == xr_strcmp(section, "update"))
        {
            if (0 == xr_strcmp(key, "github"))
                github = value;
        }
        else if (0 == xr_strcmp(section, "provides_mode"))
        {
            // pairs of id/title lines; id starts a new entry
            if (0 == xr_strcmp(key, "id"))
                m.provides_modes.push_back({xr_lowered(value), xr_string()});
            else if (0 == xr_strcmp(key, "title") && !m.provides_modes.empty())
                m.provides_modes.back().title = value;
        }
        else if (0 == xr_strcmp(section, "requires"))
            m.requires_ids.emplace_back(xr_lowered(key));
        else if (0 == xr_strcmp(section, "conflicts"))
            m.conflict_ids.emplace_back(xr_lowered(key));
        else if (0 == xr_strcmp(section, "order"))
        {
            if (0 == xr_strcmp(key, "after"))
                split_list(value, m.after_ids);
            else if (0 == xr_strcmp(key, "before"))
                split_list(value, m.before_ids);
        }
        else if (0 == xr_strcmp(section, "budget"))
        {
            if (0 == xr_strcmp(key, "spawns"))
                m.budget_spawns = u32(atoi(value));
        }
        else if (0 == xr_strcmp(section, "pda"))
        {
            if (0 == xr_strcmp(key, "layout"))
                pda_layout = value;
        }
        else if (0 == xr_strcmp(section, "commands"))
        {
            ModuleCommand& c = command_entry(m, key);
            if (c.function.empty())
                c.function = value;
            else
                Msg("! XMS: module [%s] declares console command [%s] twice - the first line stays", m.id.c_str(), key);
        }
        else if (0 == strncmp(section, "command.", 8) && section[8])
        {
            ModuleCommand& c = command_entry(m, section + 8);
            if (0 == xr_strcmp(key, "help"))
                c.help = display_text(value);
            else if (0 == xr_strcmp(key, "args"))
                c.args = display_text(value);
            else if (0 == xr_strcmp(key, "cheat"))
                c.cheat = 0 == xr_stricmp(value, "true") || 0 == xr_stricmp(value, "1") || 0 == xr_stricmp(value, "yes") ||
                    0 == xr_stricmp(value, "on");
        }
        else if (0 == xr_strcmp(section, "actions"))
            ReadActionLine(m.actions, key, value, m.id.c_str());
        else if (0 == strncmp(section, "action.", 7) && section[7])
            ReadActionKey(m.actions, section + 7, key, display_text(value), m.id.c_str());
        else if (0 == xr_strcmp(section, "quick_slots"))
            ReadQuickSlotsKey(m.quick_slots, key, value, m.id.c_str());
        else if (0 == xr_strcmp(section, "classes"))
            ReadClassLine(m.classes, key, value, m.id.c_str());
        else if (0 == xr_strcmp(section, "screens"))
            parse_screens_key(m.screens, key, value);
        else if (0 == strncmp(section, "screen.", 7) && section[7])
            parse_screen_key(entry_of(m.screens.screens, section + 7), key, value);
        else if (0 == strncmp(section, "track.", 6) && section[6])
            parse_track_key(entry_of(m.screens.tracks, section + 6), key, value);
        else if (0 == strncmp(section, "playlist.", 9) && section[9])
            parse_playlist_key(entry_of(m.screens.playlists, section + 9), key, value);
        else if (0 == xr_strcmp(section, "cursor"))
            parse_cursor_key(m.cursor, key, value);
        else if (0 == xr_strcmp(section, "radio"))
        {
            if (0 == xr_strcmp(key, "music"))
                m.screens.only_radio = 0 == xr_stricmp(value, "only");
        }
        else if (0 == xr_strcmp(section, "vfs"))
            m.vfs_maps.push_back({xr_lowered(key), value});
        else if (0 == xr_strcmp(section, "redirects"))
            m.redirect_maps.push_back({xr_lowered(key), xr_lowered(value)});
        else if (0 == xr_strcmp(section, "world"))
        {
            WorldRules& w = m.world;
            w.declared = true;
            if (const u32 rule = WorldRules::FromKey(key); rule < WorldRules::Count)
            {
                // only an explicit "no" changes anything: an absent or garbled rule keeps the game as it is
                w.keep[rule] = !(0 == xr_stricmp(value, "false") || 0 == xr_stricmp(value, "0") ||
                    0 == xr_stricmp(value, "no") || 0 == xr_stricmp(value, "off"));
            }
            else if (0 == xr_strcmp(key, "levels"))
                split_list(xr_lowered(value).c_str(), w.levels);
            else if (0 == xr_strcmp(key, "area"))
                split_list(xr_lowered(value).c_str(), w.area);
            else if (0 == xr_strcmp(key, "locked_levels"))
                split_list(xr_lowered(value).c_str(), w.locked_levels);
            else if (0 == xr_strcmp(key, "locked"))
                split_list(value, w.locked);
            else if (0 == xr_strcmp(key, "player_choice"))
            {
                xr_vector<xr_string> names;
                split_list(xr_lowered(value).c_str(), names);
                for (const xr_string& name : names)
                    if (const u32 chosen = WorldRules::FromKey(name.c_str()); chosen < WorldRules::Count)
                        w.player_choice[chosen] = true;
            }
        }
    }, true);

    // Refused values are dropped, not repaired: the Mods menu then shows a disabled button
    // instead of opening or polling something the manifest had no right to name.
    if (ValidWebsite(website.c_str()))
        m.website = std::move(website);
    else if (!website.empty())
        Msg("! XMS: module [%s] website ignored - only https://ap-pro.ru and https://moddb.com are allowed",
            m.id.c_str());
    if (ValidGithubRepo(github.c_str()))
        m.update_github = std::move(github);
    else if (!github.empty())
        Msg("! XMS: module [%s] update source ignored - [update] github must be owner/repo", m.id.c_str());
    // "plain" and "*" are words of the mode line, never a mode a module brings
    for (size_t i = m.provides_modes.size(); i-- > 0;)
    {
        const xr_string& id = m.provides_modes[i].id;
        if (!id.empty() && id != PlainMode && id != "*")
            continue;
        Msg("! XMS: module [%s] mode [%s] ignored - plain and * name the games a module is for", m.id.c_str(),
            id.c_str());
        m.provides_modes.erase(m.provides_modes.begin() + i);
    }
    // [links]: each kind by its own rule; a refused one is dropped with a word, like the website
    for (size_t kind = 0; kind != LinkKinds; ++kind)
    {
        if (links[kind].empty())
            continue;
        if (ValidLink(LinkKind(kind), links[kind].c_str()))
            m.links[kind] = std::move(links[kind]);
        else
            Msg("! XMS: module [%s] link %s ignored - it is not a page of that service", m.id.c_str(), LinkKey(LinkKind(kind)));
    }
    // the one link of an older manifest is one of the two it could be
    for (const LinkKind kind : {LinkKind::ApPro, LinkKind::ModDb})
        if (m.links[size_t(kind)].empty() && ValidLink(kind, m.website.c_str()))
            m.links[size_t(kind)] = m.website;
    if (!m.update_github.empty())
        m.links[size_t(LinkKind::GitHub)] = "https://github.com/" + m.update_github;
    if (!thumbnail.empty())
    {
        if (normalize_rel_path(thumbnail))
            m.thumbnail = std::move(thumbnail);
        else
            Msg("! XMS: module [%s] thumbnail ignored - [module] thumbnail must be a path inside the module",
                m.id.c_str());
    }
    if (!pda_layout.empty())
    {
        if (normalize_rel_path(pda_layout))
            m.pda_layout = std::move(pda_layout);
        else
            Msg("! XMS: module [%s] PDA layout ignored - [pda] layout must be a path inside the module",
                m.id.c_str());
    }
    finish_screens(m);
}

// Manifest paths arrive in whatever style the author typed. Virtual sides are
// lowercased by the callers above (the VFS is case-folded); here both sides
// get one separator style and are refused any attempt to climb out of their
// root - a manifest must not be able to name a file outside the module or
// outside gamedata.
bool normalize_rel_path(xr_string& p)
{
    xr_string out;
    out.reserve(p.size());
    for (char c : p)
        out += (c == '/') ? '\\' : c;
    while (!out.empty() && out.front() == '\\')
        out.erase(out.begin());
    while (!out.empty() && (out.back() == '\\' || out.back() == ' '))
        out.pop_back();
    if (out.empty() || out.find("..") != xr_string::npos)
        return false;
    p = std::move(out);
    return true;
}

// One id per line, same shape as order.ltx. Used for the ids the player has
// switched off and for nothing else.
void read_id_list(pcstr path, xr_vector<xr_string>& out)
{
    RawFile raw;
    if (!read_raw(path, raw))
        return;
    for (char* line = raw.data; line && *line;)
    {
        char* next = strchr(line, '\n');
        if (next)
            *next++ = 0;
        if (char* cr = strchr(line, '\r'))
            *cr = 0;
        while (*line == ' ' || *line == '\t')
            ++line;
        if (char* comment = strchr(line, ';'))
            *comment = 0;
        for (char* end = line + xr_strlen(line); end > line && (end[-1] == ' ' || end[-1] == '\t');)
            *--end = 0;
        if (*line)
            out.emplace_back(xr_lowered(line));
        line = next;
    }
}

// legacy=true marks the folder XMS shares with JSGME: a module found there is
// visible to it, and letting JSGME "activate" a module copies it into the game
// tree - the one thing a module must never do.
void discover(pcstr mods_root, bool legacy)
{
    State& s = st();
    for (const Platform::FolderEntry& entry : Platform::folder_entries(DiskName(mods_root)))
    {
        if (!entry.folder)
            continue;
        string_path manifest;
        strconcat(manifest, mods_root, entry.name.c_str(), DELIMITER "mod.ltx");
        RawFile raw;
        if (!read_raw(manifest, raw))
            continue;
        Module m;
        parse_manifest(m, raw.data);
        m.root = xr_string(mods_root) + entry.name.c_str() + DELIMITER;
        m.legacy_root = legacy;
        if (!ValidModuleId(m.id))
        {
            m.id = xr_lowered(entry.name.c_str());
            m.disabled = true;
            m.disable_reason = "invalid or missing [module] id in mod.ltx";
        }
        if (m.name.empty())
            m.name = m.id;

        // the same id in both roots: the module's own folder wins, the copy in
        // the shared one is ignored rather than silently loaded twice
        bool duplicate = false;
        for (const Module& seen : s.modules)
            if (seen.id == m.id)
            {
                duplicate = true;
                Msg("! XMS: module [%s] found in both roots, using %s", m.id.c_str(), seen.root.c_str());
                break;
            }
        if (duplicate)
            continue;

        if (legacy)
            Msg("~ XMS: module [%s] sits in the folder JSGME manages. It works, but JSGME lists it as "
                "one of its own - activating it there copies it into the game tree. Move it to modules%s",
                m.id.c_str(), DELIMITER);

        s.modules.emplace_back(std::move(m));
    }
}

// ---- ordering --------------------------------------------------------------

void order_modules(pcstr mods_root, pcstr legacy_root)
{
    State& s = st();
    auto& mods = s.modules;
    const size_t count = mods.size();
    if (!count)
        return;

    // user override order: <root>/order.ltx, one id per line, top loads first.
    // Both roots are read - an install that still keeps its modules in the
    // JSGME folder keeps the order file it already has.
    xr_unordered_map<xr_string, u32> user_rank;
    {
        xr_vector<xr_string> ranked;
        string_path order_path;
        strconcat(order_path, mods_root, "order.ltx");
        read_id_list(order_path, ranked);
        strconcat(order_path, legacy_root, "order.ltx");
        read_id_list(order_path, ranked);
        u32 rank = 0;
        for (const xr_string& id : ranked)
            user_rank.emplace(id, rank++);
    }

    xr_unordered_map<xr_string, size_t> index;
    for (size_t i = 0; i < count; ++i)
        index.emplace(mods[i].id, i);

    // requirements and declared conflicts
    for (Module& m : mods)
    {
        if (m.disabled)
            continue;
        for (const xr_string& req : m.requires_ids)
        {
            const auto it = index.find(req);
            if (it == index.end() || mods[it->second].disabled)
            {
                m.disabled = true;
                m.disable_reason = xr_string("missing required module: ") + req;
                break;
            }
        }
        if (m.disabled)
            continue;
        for (const xr_string& bad : m.conflict_ids)
        {
            const auto it = index.find(bad);
            if (it != index.end() && !mods[it->second].disabled)
            {
                m.disabled = true;
                m.disable_reason = xr_string("declares conflict with installed module: ") + bad;
                break;
            }
        }
    }

    // dependency edges: dep -> dependant
    xr_vector<xr_vector<size_t>> out_edges(count);
    xr_vector<u32> in_degree(count, 0);
    const auto add_edge = [&](size_t from, size_t to)
    {
        out_edges[from].push_back(to);
        ++in_degree[to];
    };
    for (size_t i = 0; i < count; ++i)
    {
        if (mods[i].disabled)
            continue;
        const auto link = [&](const xr_vector<xr_string>& ids, bool forward)
        {
            for (const xr_string& other : ids)
            {
                const auto it = index.find(other);
                if (it == index.end() || mods[it->second].disabled)
                    continue;
                forward ? add_edge(it->second, i) : add_edge(i, it->second);
            }
        };
        link(mods[i].requires_ids, true);
        link(mods[i].after_ids, true);
        link(mods[i].before_ids, false);
    }

    const auto rank_of = [&](size_t i) -> u32
    {
        const auto it = user_rank.find(mods[i].id);
        return it != user_rank.end() ? it->second : u32(-1);
    };

    // Kahn with deterministic tie-break: user rank, then id
    xr_vector<size_t> ready, sorted;
    for (size_t i = 0; i < count; ++i)
        if (!mods[i].disabled && !in_degree[i])
            ready.push_back(i);
    while (!ready.empty())
    {
        size_t best = 0;
        for (size_t k = 1; k < ready.size(); ++k)
        {
            const size_t a = ready[k], b = ready[best];
            if (rank_of(a) < rank_of(b) || (rank_of(a) == rank_of(b) && mods[a].id < mods[b].id))
                best = k;
        }
        const size_t current = ready[best];
        ready.erase(ready.begin() + best);
        sorted.push_back(current);
        for (const size_t next : out_edges[current])
            if (!mods[next].disabled && 0 == --in_degree[next])
                ready.push_back(next);
    }

    // whatever did not sort is part of a dependency cycle
    for (size_t i = 0; i < count; ++i)
    {
        if (mods[i].disabled)
            continue;
        if (std::find(sorted.begin(), sorted.end(), i) == sorted.end())
        {
            mods[i].disabled = true;
            mods[i].disable_reason = "dependency cycle";
        }
    }

    xr_vector<Module> final_order;
    final_order.reserve(count);
    for (const size_t i : sorted)
        final_order.emplace_back(std::move(mods[i]));
    for (Module& m : mods)
        if (!m.id.empty() && m.disabled)
            final_order.emplace_back(std::move(m));
    mods = std::move(final_order);

    u16 layer = 0;
    u32 hash = xr_fnv32_start;
    for (Module& m : mods)
    {
        if (m.disabled)
            continue;
        const u16 ns = acquire_ns(m.id);
        if (!ns)
        {
            m.disabled = true;
            m.disable_reason = "namespace registry exhausted";
            continue;
        }
        m.layer = ++layer;
        m.ns = ns;
        hash = xr_fnv32(m.id.c_str(), hash);
        hash = xr_fnv32(m.version.c_str(), hash);
    }
    s.composition_hash = hash;
}

// ---- mounting --------------------------------------------------------------

void mount_entry(const Module& m, pcstr phys, pcstr virt, u32 size, u32 modif)
{
    State& s = st();
    Overlay overlay;
    overlay.vpath = xr_lowered(virt);
    overlay.phys = phys;
    overlay.size = size;
    overlay.modif = modif;
    overlay.layer = m.layer;

    // ledger: someone already owns this virtual path
    const auto note_loser = [&](pcstr vpath) {
        const CLocatorAPI::file* prev = FS.GetFileDesc(vpath);
        if (!prev || (!prev->size_real && prev->vfs == kStandardVfs)) // skip folder placeholders
            return;
        pcstr prev_phys = ResolvePhysical(prev->name);
        xr_string loser = prev_phys ? prev_phys : prev->name;
        if (!prev_phys && prev->vfs != kStandardVfs)
            loser = xr_string("archive entry: ") + prev->name;
        AddConflict(ConflictKind::File, overlay.vpath.c_str(), loser.c_str(), overlay.phys.c_str());
    };
    note_loser(overlay.vpath.c_str());

    // A texture is one name in two containers: the one registered last is read (CLocatorAPI::exist_newest),
    // so the other container of the name loses as well.
    const size_t dot = overlay.vpath.rfind('.');
    if (dot != xr_string::npos)
    {
        const xr_string ext = overlay.vpath.substr(dot);
        if (ext == ".dds" || ext == ".ktx2")
            note_loser((overlay.vpath.substr(0, dot) + (ext == ".dds" ? ".ktx2" : ".dds")).c_str());
    }

    const CLocatorAPI::file* registered =
        FS.xms_register(overlay.vpath.c_str(), overlay.size, overlay.modif);
    if (!registered)
        return;
    s.overlays.emplace_back(std::move(overlay));
    s.redirect[registered->name] = s.overlays.size() - 1;
}

void mount_tree(const Module& m, pcstr phys_dir, pcstr virt_dir)
{
    for (const Platform::FolderEntry& entry : Platform::folder_entries(DiskName(phys_dir)))
    {
        if (tooling_entry(entry))
            continue;
        string_path phys, virt;
        strconcat(phys, phys_dir, entry.name.c_str());
        strconcat(virt, virt_dir, entry.name.c_str());
        if (entry.folder)
        {
            xr_strcat(phys, DELIMITER);
            xr_strcat(virt, DELIMITER);
            mount_tree(m, phys, virt);
            continue;
        }
        mount_entry(m, phys, virt, u32(entry.size), u32(entry.modified));
    }
}

// [vfs]: a module is free to keep any folder layout it likes and publish it
// at virtual paths through its manifest. Mounted AFTER the module's gamedata/
// mirror, so an explicit mapping wins over the module's own mirror; between
// modules the usual load order applies.
void mount_vfs_maps(const Module& m, pcstr gamedata_root)
{
    for (const PathMap& map : m.vfs_maps)
    {
        xr_string virt_rel = map.from;
        xr_string phys_rel = map.to;
        if (!normalize_rel_path(virt_rel) || !normalize_rel_path(phys_rel))
        {
            Msg("! XMS: [%s] bad [vfs] entry '%s = %s', skipped", m.id.c_str(), map.from.c_str(), map.to.c_str());
            continue;
        }

        string_path phys, virt;
        strconcat(phys, m.root.c_str(), phys_rel.c_str());
        strconcat(virt, gamedata_root, virt_rel.c_str());

        // a folder mapping mounts the tree under the virtual prefix, a file
        // mapping mounts that one file; the probe doubles as the existence check
        const auto info = Platform::file_info(DiskName(phys));
        if (!info)
        {
            Msg("! XMS: [%s] [vfs] source '%s' does not exist, skipped", m.id.c_str(), phys_rel.c_str());
            continue;
        }
        if (info->folder)
        {
            xr_strcat(phys, DELIMITER);
            xr_strcat(virt, DELIMITER);
            mount_tree(m, phys, virt);
        }
        else
            mount_entry(m, phys, virt, u32(info->size), u32(info->modified));
    }
}

// [redirects]: the retired name becomes one more overlay over the SAME
// physical file its current name resolves to. Works for renames inside the
// module and for pointing an old path at another module's (or loose base)
// file; archive-backed targets cannot be redirected to - a standard VFS entry
// cannot read out of an archive.
void mount_redirects(const Module& m, pcstr gamedata_root)
{
    for (const PathMap& map : m.redirect_maps)
    {
        xr_string old_rel = map.from;
        xr_string new_rel = map.to;
        if (!normalize_rel_path(old_rel) || !normalize_rel_path(new_rel))
        {
            Msg("! XMS: [%s] bad [redirects] entry '%s = %s', skipped", m.id.c_str(), map.from.c_str(),
                map.to.c_str());
            continue;
        }

        string_path old_virt, new_virt;
        strconcat(old_virt, gamedata_root, old_rel.c_str());
        strconcat(new_virt, gamedata_root, new_rel.c_str());

        const CLocatorAPI::file* target = FS.GetFileDesc(xr_lowered(new_virt).c_str());
        if (!target)
        {
            Msg("! XMS: [%s] redirect target '%s' not found, '%s' skipped", m.id.c_str(), new_rel.c_str(),
                old_rel.c_str());
            continue;
        }
        pcstr phys = ResolvePhysical(target->name);
        if (!phys && target->vfs == kStandardVfs)
            phys = target->name; // loose base file: its registered name IS the physical path
        if (!phys)
        {
            Msg("! XMS: [%s] redirect target '%s' lives in an archive, '%s' skipped", m.id.c_str(),
                new_rel.c_str(), old_rel.c_str());
            continue;
        }
        mount_entry(m, phys, old_virt, target->size_real, target->modif);
    }
}

void mount_all()
{
    State& s = st();
    FS_Path* gamedata = nullptr;
    if (!FS.get_path("$game_data$", &gamedata))
        return;
    for (const Module& m : s.modules)
    {
        if (m.disabled)
            continue;
        string_path overlay_root;
        strconcat(overlay_root, m.root.c_str(), "gamedata" DELIMITER);
        mount_tree(m, overlay_root, gamedata->m_Path);
        mount_vfs_maps(m, gamedata->m_Path);
    }
    // a second pass, so a redirect may point at content of ANY module
    // regardless of load order, not only at earlier layers
    for (const Module& m : s.modules)
    {
        if (m.disabled)
            continue;
        mount_redirects(m, gamedata->m_Path);
    }
}

// ---- staged module updates -------------------------------------------------
// Layout and rules: docs/dead-air/MOD_UPDATES.md 3.2-3.3.

constexpr pcstr kStagedDir = ".staged";
constexpr pcstr kStagedReady = "ready.ltx";
constexpr pcstr kStagedPayload = "payload";
constexpr pcstr kStagedPrevious = "previous";

struct StagedInfo
{
    xr_string id;
    xr_string version;
    xr_string root;   // "modules" or "mods"
    xr_string folder; // the installed module folder inside that root
    // update (the default), install - a module the Mod Browser brings, whose folder does not
    // exist yet - or remove (MOD_CATALOG 14)
    xr_string action{"update"};
};

bool is_directory(const xr_string& path)
{
    const auto info = Platform::file_info(DiskName(path.c_str()));
    return info && info->folder;
}


// A module folder that is a link into an author's working copy loses the link, not the working copy.
void remove_tree(const xr_string& path) { Platform::remove_folder(DiskName(path.c_str())); }

// Leaves what is of that name alone.
std::error_code move_folder(const xr_string& from, const xr_string& to)
{
    return Platform::rename(DiskName(from.c_str()), DiskName(to.c_str()), false);
}

bool read_staged_info(const xr_string& ready_path, StagedInfo& info)
{
    RawFile raw;
    if (!read_raw(ready_path.c_str(), raw))
        return false;
    parse_plain_ini(raw.data, [&info](pcstr section, pcstr key, pcstr value)
    {
        if (0 != xr_strcmp(section, "staged"))
            return;
        if (0 == xr_strcmp(key, "id"))
            info.id = xr_lowered(value);
        else if (0 == xr_strcmp(key, "version"))
            info.version = value;
        else if (0 == xr_strcmp(key, "root"))
            info.root = xr_lowered(value);
        else if (0 == xr_strcmp(key, "folder"))
            info.folder = value;
        else if (0 == xr_strcmp(key, "action"))
            info.action = xr_lowered(value);
    });
    return ValidFolderName(info.id) && (info.root == "modules" || info.root == "mods") &&
        ValidFolderName(info.folder) && info.folder != kStagedDir &&
        (info.action == "update" || info.action == "install" || info.action == "remove");
}

std::optional<xr_string> manifest_id(const xr_string& module_dir)
{
    RawFile raw;
    if (!read_raw((module_dir + DELIMITER "mod.ltx").c_str(), raw))
        return std::nullopt;
    Module probe;
    parse_manifest(probe, raw.data);
    return std::move(probe.id);
}

bool manifest_id_is(const xr_string& module_dir, const xr_string& id) { return manifest_id(module_dir) == id; }

// Whether discovery calls the module in this folder so: by the folder's own name when its manifest has no valid id.
bool goes_by(const xr_string& module_dir, const xr_string& folder, const xr_string& id)
{
    const std::optional<xr_string> own = manifest_id(module_dir);
    return own && (ValidModuleId(*own) ? *own : xr_lowered(folder.c_str())) == id;
}

// The Mods menu relaunches the game while the old process is still shutting down, and a
// folder cannot be renamed while that process has a file open in it.
void wait_for_relaunch_parent()
{
    u32 process = 0;
    scan(Platform::variable("DAR_RELAUNCH_WAIT_PID"), process);
    Platform::set_variable("DAR_RELAUNCH_WAIT_PID", "");
    if (process && process != Platform::process_id())
        Platform::wait_for_process(process, 30000);
}

// Two renames with the old folder parked in between, so every point of failure - including a
// power cut between them - leaves either the old module or the new one, never neither.
void apply_staged(pcstr game_root, const xr_string& dir, const StagedInfo& info)
{
    const xr_string target = xr_string(game_root) + info.root + DELIMITER + info.folder;
    const xr_string payload = dir + kStagedPayload;
    const xr_string previous = dir + kStagedPrevious;
    const bool has_target = is_directory(target);
    const bool has_previous = is_directory(previous);

    if (info.action == "remove")
    {
        if (has_target && !goes_by(target, info.folder, info.id))
        {
            Msg("~ XMS: module [%s] is no longer installed - staged removal discarded", info.id.c_str());
            remove_tree(dir);
            return;
        }
        // parked inside the staging folder first: a folder that cannot move is still in use
        const std::error_code error = has_target ? move_folder(target, previous) : std::error_code();
        if (error)
        {
            Msg("! XMS: module [%s] is in use (error %d) - its removal stays staged", info.id.c_str(), error.value());
            return;
        }
        remove_tree(dir);
        Catalog::MarkInstalled(info.id.c_str(), false);
        Msg("* XMS: module [%s] removed", info.id.c_str());
        return;
    }
    if (info.action == "install")
    {
        if (!is_directory(payload) || !manifest_id_is(payload, info.id) || has_target)
        {
            Msg("! XMS: staged installation of [%s] %s - discarded", info.id.c_str(),
                has_target ? "meets a folder that already exists" : "holds no such module");
            remove_tree(dir);
            return;
        }
        if (const std::error_code error = move_folder(payload, target))
        {
            Msg("! XMS: module [%s] %s could not be moved in (error %d) - the installation stays staged",
                info.id.c_str(), info.version.c_str(), error.value());
            return;
        }
        remove_tree(dir);
        Catalog::MarkInstalled(info.id.c_str(), true);
        Msg("* XMS: module [%s] %s installed", info.id.c_str(), info.version.c_str());
        return;
    }

    if (!is_directory(payload) || !manifest_id_is(payload, info.id))
    {
        if (!has_target && has_previous)
            move_folder(previous, target);
        Msg("! XMS: staged update of [%s] holds no such module - discarded", info.id.c_str());
        remove_tree(dir);
        return;
    }
    if (has_target ? !manifest_id_is(target, info.id) : !has_previous)
    {
        Msg("~ XMS: module [%s] is no longer installed - staged update %s discarded", info.id.c_str(),
            info.version.c_str());
        remove_tree(dir);
        return;
    }

    if (has_target)
    {
        remove_tree(previous);
        if (const std::error_code error = move_folder(target, previous))
        {
            Msg("! XMS: module [%s] is in use (error %d) - update %s stays staged", info.id.c_str(),
                error.value(), info.version.c_str());
            return;
        }
    }
    if (const std::error_code error = move_folder(payload, target))
    {
        move_folder(previous, target);
        Msg("! XMS: module [%s] update %s could not be moved in (error %d) - previous version kept",
            info.id.c_str(), info.version.c_str(), error.value());
        return;
    }

    Platform::remove_file(DiskName((dir + kStagedReady).c_str()));
    remove_tree(dir);
    Msg("* XMS: module [%s] updated to %s", info.id.c_str(), info.version.c_str());
}

// Runs before discovery: the one moment no module file is open by this process.
void apply_staged_updates(pcstr game_root)
{
    const xr_string& root = st().staged_root;
    xr_vector<xr_string> ids;
    for (const Platform::FolderEntry& entry : Platform::folder_entries(DiskName(root.c_str())))
        if (entry.folder && ValidFolderName(entry.name))
            ids.emplace_back(entry.name);
    if (ids.empty() && !is_directory(root))
        return;

    bool waited = false;
    for (const xr_string& id : ids)
    {
        const xr_string dir = root + id + DELIMITER;
        StagedInfo info;
        // no ready.ltx = an interrupted download; the Mods menu clears it, nothing is applied
        if (!read_staged_info(dir + kStagedReady, info) || info.id != id)
            continue;
        if (!waited)
        {
            waited = true;
            wait_for_relaunch_parent();
        }
        apply_staged(game_root, dir, info);
    }
    // fails while anything is left inside, which is the point
    Platform::remove_empty_folder(DiskName(root.c_str()));
}

// The modes the enabled modules bring, in load order, with the declaration of each id that counts.
std::vector<std::vector<Names::Declaration>> mode_declarations(xr_vector<const Module*>& owners)
{
    xr_vector<xr_vector<xr_string>> ids;
    for (const Module& m : st().modules)
    {
        if (m.disabled)
            continue;
        owners.push_back(&m);
        xr_vector<xr_string>& own = ids.emplace_back();
        for (const ProvidedMode& p : m.provides_modes)
            own.push_back(p.id);
    }
    return Names::FirstDeclarations(ids);
}
} // namespace

// ---- public API ------------------------------------------------------------

bool ValidModuleId(const std::string_view id)
{
    // "xms." is reserved for the engine's own persistent blobs (xms.save_data/load_data resolve it
    // before any module), so a module taking such an id would alias a core save chunk
    return id.find_first_not_of('.') != std::string_view::npos && !id.starts_with("xms.") &&
        std::ranges::all_of(id, [](const char c) {
            return (c >= 'a' && c <= 'z') || (c >= '0' && c <= '9') || c == '_' || c == '.' || c == '-';
        });
}

bool ValidFolderName(const std::string_view name)
{
    // "." and ".." end with a dot as well; what follows a ';' would be lost in ready.ltx
    return !name.empty() && name.back() != '.' && name.back() != ' ' && name.find_first_of("\\/:*?\"<>|;") == std::string_view::npos;
}

void InitializeAndMount()
{
    State& s = st();
    if (s.initialized)
        return;
    s.initialized = true;

    FS_Path* fs_root = nullptr;
    if (!FS.get_path("$fs_root$", &fs_root) || !FS.path_exist("$game_data$") ||
        !FS.path_exist("$app_data_root$"))
        return;

    // Modules live in their OWN root. mods\ is the folder JSGME manages (it is
    // the same directory as MODS\ - Windows does not care about the case), and
    // a module there is a module JSGME offers to copy into the game tree, which
    // is exactly the merge a module exists to avoid. Still read, because
    // modules already installed there have to keep working.
    string_path mods_root, legacy_root;
    strconcat(mods_root, fs_root->m_Path, "modules" DELIMITER);
    strconcat(legacy_root, fs_root->m_Path, "mods" DELIMITER);

    FS.update_path(s.registry_path, "$app_data_root$", "xms_registry.ltx");
    FS.update_path(s.report_path, "$app_data_root$", "xms_report.json");

    // A module JSGME has already copied over the game leaves its manifest in
    // the root. Nothing here can undo that - say so, loudly. The check is
    // physical on purpose: FS.exist asks the virtual namespace, which does not
    // know about the game root while it is still coming up.
    {
        string_path stray;
        strconcat(stray, fs_root->m_Path, "mod.ltx");
        RawFile raw;
        if (read_raw(stray, raw))
            Msg("! XMS: mod.ltx in the game root - a module was installed with JSGME. Deactivate it there: "
                "its files are now merged into the game and are being applied twice");
    }

    s.staged_root = xr_string(mods_root) + kStagedDir + DELIMITER;
    Catalog::Begin(fs_root->m_Path);
    apply_staged_updates(fs_root->m_Path);

    discover(mods_root, false);
    discover(legacy_root, true);

    // The player's own on/off list, one id per line. Kept next to the modules
    // rather than in appdata so it travels with the install, exactly like
    // order.ltx does - and in ONE place, whichever root a module happens to sit
    // in, so moving a module never leaves a stale switch behind.
    {
        xr_vector<xr_string> off;
        string_path off_path;
        strconcat(off_path, mods_root, "disabled.ltx");
        read_id_list(off_path, off);
        for (Module& m : s.modules)
            for (const xr_string& id : off)
                if (m.id == id)
                {
                    m.disabled = m.switched_off = true;
                    m.disable_reason = "switched off in disabled.ltx";
                    break;
                }
    }

    // revocations and protected mode are decided before any module mounts or script runs,
    // and with no module at all: protection, once on, stays on
    {
        FS_Path* app_data = nullptr;
        FS.get_path("$app_data_root$", &app_data);
        Catalog::Evaluate(s.modules, fs_root->m_Path, app_data ? app_data->m_Path : fs_root->m_Path);
    }
    if (s.modules.empty())
        return;

    load_registry();
    order_modules(mods_root, legacy_root);
    mount_all();
    save_registry();

    u32 enabled = 0;
    for (const Module& m : s.modules)
    {
        if (m.disabled)
            Msg("! XMS: module [%s] disabled: %s", m.id.c_str(), m.disable_reason.c_str());
        else
        {
            Msg("* XMS: [%u] %s %s (ns=%u, %s)", u32(m.layer), m.id.c_str(), m.version.c_str(), u32(m.ns),
                m.root.c_str());
            ++enabled;
        }
    }
    s.active = enabled != 0;
    // a mode id is one for the whole game: the first module in load order that brings it is the one the
    // new-game screen offers (ModeOffered)
    {
        xr_vector<const Module*> owners;
        const auto declared = mode_declarations(owners);
        for (size_t i = 0; i < owners.size(); ++i)
            for (size_t n = 0; n < declared[i].size(); ++n)
            {
                if (declared[i][n].counts)
                    continue;
                const Module& m = *owners[i];
                const Module& first = *owners[declared[i][n].keeper];
                const xr_string& id = m.provides_modes[n].id;
                if (&first == &m)
                    Msg("! XMS: module [%s] brings mode [%s] twice - the first declaration stays", m.id.c_str(), id.c_str());
                else
                    Msg("! XMS: module [%s] brings mode [%s], which module [%s] brings earlier in the load order - the "
                        "new-game screen offers [%s]'s", m.id.c_str(), id.c_str(), first.id.c_str(), first.id.c_str());
                AddConflict(ConflictKind::Name, ("mode " + id).c_str(), m.id.c_str(), first.id.c_str());
            }
    }
    Msg("* XMS: %u module(s) enabled, %zu overlay file(s), %zu conflict(s)", enabled, s.overlays.size(),
        Conflicts().size());
    Assets::Build();
    WriteReport();
}

bool Active() { return st().active; }
const xr_vector<Module>& Modules() { return st().modules; }

const Module* FindModule(pcstr id)
{
    for (const Module& m : st().modules)
        if (0 == xr_strcmp(m.id.c_str(), id))
            return &m;
    return nullptr;
}

u32 CompositionHash() { return st().composition_hash; }

bool ValidWebsite(pcstr url)
{
    constexpr std::string_view scheme = "https://";
    constexpr std::string_view hosts[] = {"ap-pro.ru", "www.ap-pro.ru", "moddb.com", "www.moddb.com"};
    const std::string_view text = url ? std::string_view(url) : std::string_view();
    if (text.size() <= scheme.size() || text.size() > 512 || text.substr(0, scheme.size()) != scheme)
        return false;

    // The host is everything up to the first '/', compared whole: a prefix test would pass
    // ap-pro.ru.evil.example and ap-pro.ru@evil.example.
    const std::string_view rest = text.substr(scheme.size());
    const size_t slash = rest.find('/');
    xr_string host(rest.substr(0, slash));
    xr_strlwr(host);
    if (std::ranges::find(hosts, std::string_view(host)) == std::end(hosts))
        return false;

    const std::string_view path = slash == std::string_view::npos ? std::string_view() : rest.substr(slash);
    return std::ranges::all_of(path, [](char c)
    {
        return (c >= 'a' && c <= 'z') || (c >= 'A' && c <= 'Z') || (c >= '0' && c <= '9') ||
            std::string_view("-._~/?#&=%+").find(c) != std::string_view::npos;
    });
}

pcstr LinkKey(LinkKind kind)
{
    static constexpr pcstr keys[LinkKinds] = {"ap_pro", "moddb", "github", "telegram", "discord", "boosty", "patreon"};
    return keys[size_t(kind) < LinkKinds ? size_t(kind) : 0];
}

bool ValidLink(LinkKind kind, pcstr url)
{
    constexpr std::string_view scheme = "https://";
    const std::string_view text = url ? std::string_view(url) : std::string_view();
    if (text.size() <= scheme.size() || text.size() > 512 || text.substr(0, scheme.size()) != scheme)
        return false;
    // the host whole, as in ValidWebsite: a prefix would pass t.me.evil.example and t.me@evil.example
    const std::string_view rest = text.substr(scheme.size());
    const size_t slash = rest.find('/');
    xr_string host(rest.substr(0, slash));
    xr_strlwr(host);
    const std::string_view path = slash == std::string_view::npos ? std::string_view() : rest.substr(slash);
    if (!std::ranges::all_of(path, [](char c)
        {
            return (c >= 'a' && c <= 'z') || (c >= 'A' && c <= 'Z') || (c >= '0' && c <= '9') ||
                std::string_view("-._~/?#&=%+").find(c) != std::string_view::npos;
        }))
        return false;
    const auto on = [&](std::initializer_list<std::string_view> hosts)
    {
        return std::ranges::find(hosts, std::string_view(host)) != hosts.end();
    };
    // a page of the service, not the service's front door
    const bool page = path.size() > 1;
    switch (kind)
    {
    case LinkKind::ApPro: return on({"ap-pro.ru", "www.ap-pro.ru"});
    case LinkKind::ModDb: return on({"moddb.com", "www.moddb.com"});
    case LinkKind::GitHub: return on({"github.com"}) && page;
    case LinkKind::Telegram: return on({"t.me", "telegram.me"}) && page;
    case LinkKind::Discord:
        return (on({"discord.gg"}) && page) || (on({"discord.com", "www.discord.com"}) && path.starts_with("/invite/") && path.size() > 8);
    case LinkKind::Boosty: return on({"boosty.to"}) && page;
    case LinkKind::Patreon: return on({"patreon.com", "www.patreon.com"}) && page;
    }
    return false;
}

bool ValidGithubRepo(pcstr repo)
{
    const std::string_view text = repo ? std::string_view(repo) : std::string_view();
    const size_t slash = text.find('/');
    if (slash == std::string_view::npos)
        return false;
    const std::string_view owner = text.substr(0, slash);
    const std::string_view name = text.substr(slash + 1);
    const auto alnum = [](char c) { return (c >= 'a' && c <= 'z') || (c >= 'A' && c <= 'Z') || (c >= '0' && c <= '9'); };
    if (owner.empty() || owner.size() > 39 || name.empty() || name.size() > 100 || name == "." || name == "..")
        return false;
    return std::ranges::all_of(owner, [&](char c) { return alnum(c) || c == '-'; }) &&
        std::ranges::all_of(name, [&](char c) { return alnum(c) || c == '-' || c == '.' || c == '_'; });
}

xr_string StagedRoot() { return st().staged_root; }

namespace
{
// The folder an installed module lies in: with its id, all the next start knows it by. False when one of the two is no
// name the game can move a folder by.
bool folder_to_move(const Module& m, xr_string& folder, xr_string& err)
{
    // root is "<game>\<modules|mods>\<folder>\"
    folder = m.root.substr(0, m.root.size() - 1);
    folder.erase(0, folder.find_last_of("\\/") + 1);
    if (ValidFolderName(folder) && ValidFolderName(m.id))
        return true;
    err = "unsupported module id or folder name";
    return false;
}
} // namespace

bool MarkStagedReady(pcstr module_id, pcstr version, xr_string& err)
{
    const Module* m = FindModule(module_id);
    if (!m || st().staged_root.empty())
    {
        err = "no such module";
        return false;
    }
    xr_string folder;
    if (!folder_to_move(*m, folder, err))
        return false;

    const xr_string path = st().staged_root + m->id + DELIMITER + kStagedReady;
    const std::string text = std::format("; XMS staged module update. Machine-written, applied by the next start.\n[staged]\n"
                                         "id = {}\nversion = {}\nroot = {}\nfolder = {}\n",
        m->id.c_str(), version, m->legacy_root ? "mods" : "modules", folder.c_str());
    if (Platform::replace_file(DiskName(path.c_str()), Platform::bytes_of(text), true))
    {
        err = "cannot write ready.ltx";
        return false;
    }
    return true;
}

namespace
{
bool write_ready(const xr_string& id, pcstr version, pcstr root, const xr_string& folder, pcstr action, xr_string& err)
{
    const xr_string path = st().staged_root + id + DELIMITER + kStagedReady;
    const std::string text = std::format("; XMS staged module change. Machine-written, applied by the next start.\n[staged]\n"
                                         "id = {}\nversion = {}\nroot = {}\nfolder = {}\naction = {}\n",
        id.c_str(), version, root, folder.c_str(), action);
    if (Platform::replace_file(DiskName(path.c_str()), Platform::bytes_of(text), true))
    {
        err = "cannot write ready.ltx";
        return false;
    }
    return true;
}
} // namespace

bool MarkStagedInstall(pcstr module_id, pcstr version, xr_string& err)
{
    if (st().staged_root.empty() || !ValidModuleId(module_id) || !ValidFolderName(module_id))
    {
        err = "invalid module id";
        return false;
    }
    if (FindModule(module_id))
    {
        err = "the module is installed already";
        return false;
    }
    FS_Path* fs_root = nullptr;
    if (!FS.get_path("$fs_root$", &fs_root) || is_directory(xr_string(fs_root->m_Path) + "modules" DELIMITER + module_id))
    {
        err = "modules\\" + xr_string(module_id) + " exists already";
        return false;
    }
    return write_ready(module_id, version, "modules", module_id, "install", err);
}

bool MountFile(pcstr relative_path, pcstr physical_path, u16 layer)
{
    State& s = st();
    FS_Path* gamedata = nullptr;
    if (!relative_path || !physical_path || !FS.get_path("$game_data$", &gamedata))
        return false;
    const auto info = Platform::file_info(DiskName(physical_path));
    if (!info || info->folder)
        return false;
    string_path virt;
    strconcat(virt, gamedata->m_Path, relative_path);
    const xr_string vpath = xr_lowered(virt);
    for (auto& [name, index] : s.redirect)
    {
        Overlay& overlay = s.overlays[index];
        if (overlay.vpath != vpath)
            continue;
        overlay.phys = physical_path;
        overlay.size = u32(info->size);
        overlay.modif = u32(info->modified);
        overlay.layer = layer;
        FS.xms_register(vpath.c_str(), overlay.size, overlay.modif);
        return true;
    }
    Overlay overlay;
    overlay.vpath = vpath;
    overlay.phys = physical_path;
    overlay.size = u32(info->size);
    overlay.modif = u32(info->modified);
    overlay.layer = layer;
    const CLocatorAPI::file* registered = FS.xms_register(overlay.vpath.c_str(), overlay.size, overlay.modif);
    if (!registered)
        return false;
    s.overlays.emplace_back(std::move(overlay));
    s.redirect[registered->name] = s.overlays.size() - 1;
    return true;
}

bool StageRemoval(pcstr module_id, xr_string& err)
{
    const Module* m = FindModule(module_id);
    if (!m || st().staged_root.empty())
    {
        err = "no such module";
        return false;
    }
    xr_string folder;
    if (!folder_to_move(*m, folder, err))
        return false;
    // a staged update of the same module is dropped: the module is going away
    remove_tree(st().staged_root + m->id + DELIMITER + kStagedPayload);
    return write_ready(m->id, m->version.c_str(), m->legacy_root ? "mods" : "modules", folder, "remove", err);
}

xr_string StagedAction(pcstr module_id)
{
    if (st().staged_root.empty() || !ValidFolderName(module_id))
        return {};
    StagedInfo info;
    if (!read_staged_info(st().staged_root + module_id + DELIMITER + kStagedReady, info) || info.id != module_id)
        return {};
    return info.action;
}

void DiscardStaged(pcstr module_id)
{
    if (!st().staged_root.empty() && ValidFolderName(module_id))
        remove_tree(st().staged_root + module_id);
}

void DiscardUnarmedStaged()
{
    const xr_string& root = st().staged_root;
    if (root.empty())
        return;
    xr_vector<xr_string> unarmed;
    for (const Platform::FolderEntry& entry : Platform::folder_entries(DiskName(root.c_str())))
    {
        if (!entry.folder || !ValidFolderName(entry.name))
            continue;
        const xr_string ready = root + entry.name.c_str() + DELIMITER + kStagedReady;
        if (!Platform::file_info(DiskName(ready.c_str())))
            unarmed.emplace_back(entry.name);
    }

    for (const xr_string& name : unarmed)
        remove_tree(root + name);
    Platform::remove_empty_folder(DiskName(root.c_str()));
}

bool StagedVersion(pcstr module_id, xr_string& version)
{
    if (st().staged_root.empty() || !ValidFolderName(module_id))
        return false;
    StagedInfo info;
    if (!read_staged_info(st().staged_root + module_id + DELIMITER + kStagedReady, info) || info.id != module_id)
        return false;
    version = info.version;
    return true;
}

pcstr ResolvePhysical(pcstr registered_name)
{
    State& s = st();
    if (s.redirect.empty())
        return nullptr;
    const auto it = s.redirect.find(registered_name);
    return it != s.redirect.end() ? s.overlays[it->second].phys.c_str() : nullptr;
}

void OnRescanPath(pcstr full_path)
{
    State& s = st();
    if (!s.active)
        return;
    const size_t prefix_len = xr_strlen(full_path);
    // drop stale interned keys under the prefix, then re-register so overlays win again
    for (auto it = s.redirect.begin(); it != s.redirect.end();)
    {
        if (0 == strncmp(s.overlays[it->second].vpath.c_str(), full_path, prefix_len))
            it = s.redirect.erase(it);
        else
            ++it;
    }
    for (size_t i = 0; i < s.overlays.size(); ++i)
    {
        Overlay& overlay = s.overlays[i];
        if (0 != strncmp(overlay.vpath.c_str(), full_path, prefix_len))
            continue;
        const CLocatorAPI::file* registered =
            FS.xms_register(overlay.vpath.c_str(), overlay.size, overlay.modif);
        if (registered)
            s.redirect[registered->name] = i;
    }
}

u16 LayerOfPath(pcstr physical_path)
{
    if (!physical_path)
        return 0;
    for (const Module& m : st().modules)
    {
        if (m.disabled)
            continue;
        if (0 == xr_strnicmp(physical_path, m.root.c_str(), m.root.size()))
            return m.layer;
    }
    return 0;
}

u16 OwnerLayer(pcstr registered_name)
{
    const State& s = st();
    if (!registered_name || s.redirect.empty())
        return 0;
    const auto it = s.redirect.find(registered_name);
    return it != s.redirect.end() ? s.overlays[it->second].layer : 0;
}

const Module* FileOwner(pcstr path_alias, pcstr relative_path)
{
    if (!st().active || !path_alias || !relative_path)
        return nullptr;
    string_path full;
    FS.update_path(full, path_alias, relative_path);
    xr_strlwr(full);
    const CLocatorAPI::file* desc = FS.GetFileDesc(full);
    return desc ? ModuleOfLayer(OwnerLayer(desc->name)) : nullptr;
}

bool LevelHasOwnTerrain(pcstr folder)
{
    const auto file = [folder](pcstr name) {
        string_path full;
        strconcat(full, folder, name);
        xr_strlwr(full);
        return FS.GetFileDesc(full);
    };
    const CLocatorAPI::file* terrain = file("level.voxels");
    if (!terrain)
        return false;
    const CLocatorAPI::file* level = file("level");
    return !st().active || !level || OwnerLayer(terrain->name) == OwnerLayer(level->name);
}

bool SetModuleEnabled(pcstr id, bool enabled, xr_string& err)
{
    err.clear();
    if (!id || !id[0])
    {
        err = "no module id";
        return false;
    }
    const xr_string wanted = xr_lowered(id);

    bool known = false;
    for (const Module& m : st().modules)
        known |= (m.id == wanted);
    if (!known)
    {
        err = "no such module (see xms_list)";
        return false;
    }

    // One list for every module, in the modules root - a module that later
    // moves between roots must not leave a switch behind in the old one.
    FS_Path* fs_root = nullptr;
    if (!FS.get_path("$fs_root$", &fs_root))
    {
        err = "no game root";
        return false;
    }
    string_path list_path;
    strconcat(list_path, fs_root->m_Path, "modules" DELIMITER);
    Platform::make_folder(DiskName(list_path));
    xr_strcat(list_path, sizeof(list_path), "disabled.ltx");

    xr_vector<xr_string> off;
    read_id_list(list_path, off);
    bool changed = false;
    if (enabled)
    {
        for (size_t i = 0; i < off.size();)
        {
            if (off[i] == wanted)
            {
                off.erase(off.begin() + i);
                changed = true;
            }
            else
                ++i;
        }
    }
    else
    {
        bool present = false;
        for (const xr_string& s : off)
            present |= (s == wanted);
        if (!present)
        {
            off.push_back(wanted);
            changed = true;
        }
    }
    if (!changed)
        return true;

    CMemoryWriter list;
    list.w_string("; XMS: modules switched off by the player, one id per line.");
    list.w_string("; Written by xms_disable / xms_enable. Nothing is copied anywhere -");
    list.w_string("; a module stays where it is and is simply not mounted next start.");
    for (const xr_string& s : off)
        list.w_string(s.c_str());
    if (!FS.replace_file(list_path, list.pointer(), list.size(), true))
    {
        err = xr_string("cannot write ") + list_path;
        return false;
    }
    return true;
}

bool ModuleEnabledNextStart(pcstr id)
{
    FS_Path* fs_root = nullptr;
    if (!id || !FS.get_path("$fs_root$", &fs_root))
        return true;
    string_path list_path;
    strconcat(list_path, fs_root->m_Path, "modules" DELIMITER "disabled.ltx");
    xr_vector<xr_string> off;
    read_id_list(list_path, off);
    return std::find(off.begin(), off.end(), xr_lowered(id)) == off.end();
}

void AddConflict(ConflictKind kind, pcstr subject, pcstr loser, pcstr winner)
{
    ConflictRow row;
    row.kind = kind;
    row.subject = subject ? subject : "";
    row.loser = loser ? loser : "";
    row.winner = winner ? winner : "";
    const std::lock_guard guard(st().conflicts_lock);
    st().conflicts.emplace_back(std::move(row));
}

xr_vector<ConflictRow> Conflicts()
{
    const std::lock_guard guard(st().conflicts_lock);
    return st().conflicts;
}

void FindOwnedFiles(pcstr needle, xr_vector<OwnedFile>& out, size_t limit)
{
    out.clear();
    if (!needle || !needle[0])
        return;

    const xr_string lowered = xr_lowered(needle);

    const State& s = st();
    for (const Overlay& overlay : s.overlays)
    {
        // vpath is already lowercase at registration time
        if (xr_string::npos == overlay.vpath.find(lowered))
            continue;

        OwnedFile& row = out.emplace_back();
        row.vpath = overlay.vpath;
        row.physical = overlay.phys;
        for (const Module& m : s.modules)
            if (m.layer == overlay.layer)
            {
                row.module_id = m.id;
                break;
            }
        if (out.size() >= limit)
            return;
    }
}

namespace
{
void json_escape(std::string& out, pcstr text)
{
    for (pcstr c = text; *c; ++c)
    {
        switch (*c)
        {
        case '"': out += "\\\""; break;
        case '\\': out += "\\\\"; break;
        case '\n': out += "\\n"; break;
        case '\r': break;
        case '\t': out += "\\t"; break;
        default:
            if (u8(*c) >= 0x20)
                out += *c;
        }
    }
}

pcstr kind_name(ConflictKind kind)
{
    switch (kind)
    {
    case ConflictKind::File: return "file";
    case ConflictKind::LtxSection: return "ltx_section";
    case ConflictKind::LtxKey: return "ltx_key";
    case ConflictKind::XmlPatch: return "xml_patch";
    case ConflictKind::Script: return "script";
    case ConflictKind::Name: return "name";
    default: return "other";
    }
}
} // namespace

void WriteReport()
{
    State& s = st();
    if (!s.report_path[0])
        return;
    std::string text;
    const auto add = [out = std::back_inserter(text)]<typename... Args>(const std::format_string<Args...> line, Args&&... args) {
        std::format_to(out, line, std::forward<Args>(args)...);
    };
    add("{{\n  \"composition_hash\": {},\n  \"modules\": [\n", s.composition_hash);
    for (size_t i = 0; i < s.modules.size(); ++i)
    {
        const Module& m = s.modules[i];
        text += "    {\"id\": \"";
        json_escape(text, m.id.c_str());
        text += "\", \"version\": \"";
        json_escape(text, m.version.c_str());
        add("\", \"layer\": {}, \"ns\": {}, \"enabled\": {}", u32(m.layer), u32(m.ns),
            m.disabled ? "false" : "true");
        if (m.disabled)
        {
            text += ", \"reason\": \"";
            json_escape(text, m.disable_reason.c_str());
            text += "\"";
        }
        add("}}{}\n", i + 1 < s.modules.size() ? "," : "");
    }
    text += "  ],\n  \"conflicts\": [\n";
    const xr_vector<ConflictRow> conflicts = Conflicts();
    for (size_t i = 0; i < conflicts.size(); ++i)
    {
        const ConflictRow& row = conflicts[i];
        add("    {{\"kind\": \"{}\", \"subject\": \"", kind_name(row.kind));
        json_escape(text, row.subject.c_str());
        text += "\", \"loser\": \"";
        json_escape(text, row.loser.c_str());
        text += "\", \"winner\": \"";
        json_escape(text, row.winner.c_str());
        add("\"}}{}\n", i + 1 < conflicts.size() ? "," : "");
    }
    text += "  ]\n}\n";
    (void)Platform::replace_file(DiskName(s.report_path), Platform::bytes_of(text), false);
}

bool SpawnRange(pcstr module_id, u32 size, u32& base)
{
    State& s = st();
    if (const auto it = s.range_by_id.find(module_id); it != s.range_by_id.end())
    {
        SpawnRangeRec& rec = it->second;
        base = rec.base;
        // a module that raised its [budget] spawns keeps its ids and grows in place, as long as no other
        // module's range starts in the ids it now wants; moving it would orphan the objects saves hold
        if (size > rec.size)
        {
            bool free = rec.base + size <= kSpawnIdCeiling;
            for (const auto& [id, other] : s.range_by_id)
                free = free && (&other == &rec || other.base >= rec.base + size || other.base + other.size <= rec.base);
            if (free)
            {
                Msg("* XMS: spawn range of [%s] grows %u -> %u ids", module_id, rec.size, size);
                rec.size = size;
                s.registry_dirty = true;
                save_registry();
            }
            else
            {
                // asked once per object composed: said once per module
                static xr_set<xr_string> told;
                if (told.insert(module_id).second)
                    Msg("! XMS: spawn range of [%s] cannot grow to %u ids: another module's range follows it", module_id, size);
            }
        }
        return true;
    }
    u32 candidate = kSpawnRangeFloor;
    for (const auto& [_, rec] : s.range_by_id)
        candidate = std::max(candidate, rec.base + rec.size);
    if (candidate + size > kSpawnIdCeiling)
    {
        Msg("! XMS: spawn id space exhausted for [%s] (%u+%u > %u)", module_id, candidate, size, kSpawnIdCeiling);
        return false;
    }
    SpawnRangeRec rec;
    rec.base = candidate;
    rec.size = size;
    rec.next = candidate;
    s.range_by_id[module_id] = rec;
    s.registry_dirty = true;
    save_registry();
    base = candidate;
    return true;
}

bool SpawnRangeOf(pcstr module_id, u32& base, u32& size)
{
    State& s = st();
    const auto it = s.range_by_id.find(module_id);
    if (it == s.range_by_id.end())
        return false;
    base = it->second.base;
    size = it->second.size;
    return true;
}

bool SpawnLocalId(pcstr module_id, pcstr key, u32& id)
{
    State& s = st();
    auto& keys = s.keys_by_id[module_id];
    if (const auto it = keys.find(key); it != keys.end())
    {
        id = it->second;
        return true;
    }
    const auto range_it = s.range_by_id.find(module_id);
    if (range_it == s.range_by_id.end())
        return false;
    SpawnRangeRec& rec = range_it->second;
    if (rec.next >= rec.base + rec.size)
    {
        Msg("! XMS: spawn budget of [%s] exhausted (%u ids)", module_id, rec.size);
        return false;
    }
    id = rec.next++;
    keys[key] = id;
    s.registry_dirty = true;
    save_registry();
    return true;
}

bool SpawnRangeValid(pcstr module_id, u32 base, u32 size)
{
    if (!module_id || !size || base < kSpawnRangeFloor || size > kSpawnIdCeiling || base > kSpawnIdCeiling - size)
        return false;
    for (const auto& [id, rec] : st().range_by_id)
        if (xr_strcmp(id.c_str(), module_id) && base < rec.base + rec.size && rec.base < base + size)
            return false;
    return true;
}

void AdoptSpawnRange(pcstr module_id, u32 base, u32 size)
{
    State& s = st();
    const auto it = s.range_by_id.find(module_id);
    if (it != s.range_by_id.end())
        return; // local registry wins; it is grow-only anyway
    if (!SpawnRangeValid(module_id, base, size))
    {
        Msg("! XMS: the save's spawn range of [%s] (%u+%u) is not one a module can have: ignored", module_id, base, size);
        return;
    }
    SpawnRangeRec rec;
    rec.base = base;
    rec.size = size;
    rec.next = base;
    s.range_by_id[module_id] = rec;
    s.registry_dirty = true;
    save_registry();
}

bool LevelId(pcstr level_name, u8& id)
{
    State& s = st();
    const xr_string key = xr_lowered(level_name);
    if (const auto it = s.level_id_by_name.find(key); it != s.level_id_by_name.end())
    {
        id = it->second;
        return true;
    }
    // base game ids live well below 128; module levels take 128..254
    u8 candidate = 128;
    for (const auto& [_, taken] : s.level_id_by_name)
        candidate = std::max<u8>(candidate, u8(taken + 1));
    if (candidate >= 255)
    {
        Msg("! XMS: level id space exhausted for [%s]", level_name);
        return false;
    }
    s.level_id_by_name[key] = candidate;
    s.registry_dirty = true;
    save_registry();
    id = candidate;
    return true;
}

void AdoptLevelId(pcstr level_name, u8 id)
{
    State& s = st();
    const xr_string key = xr_lowered(level_name);
    if (s.level_id_by_name.find(key) != s.level_id_by_name.end())
        return;
    s.level_id_by_name[key] = id;
    s.registry_dirty = true;
    save_registry();
}

void SetActiveModes(pcstr csv, const xr_vector<xr_string>& modifiers)
{
    State& s = st();
    s.active_modes.clear();
    s.active_modes_csv = csv ? xr_lowered(csv) : "";
    split_list(s.active_modes_csv.c_str(), s.active_modes);
    const auto is_modifier = [&modifiers](const xr_string& mode) {
        return std::find(modifiers.begin(), modifiers.end(), mode) != modifiers.end();
    };
    if (std::erase_if(s.active_modes, is_modifier))
    {
        s.active_modes_csv.clear();
        for (const xr_string& mode : s.active_modes)
        {
            if (!s.active_modes_csv.empty())
                s.active_modes_csv += ",";
            s.active_modes_csv += mode;
        }
    }
    Msg("* XMS: active modes: [%s]", s.active_modes_csv.empty() ? "none" : s.active_modes_csv.c_str());
}

pcstr ActiveModesCsv() { return st().active_modes_csv.c_str(); }

bool ModeActive(pcstr mode_id)
{
    if (!mode_id || !mode_id[0])
        return true;
    const xr_string needle = xr_lowered(mode_id);
    for (const xr_string& mode : st().active_modes)
        if (mode == needle)
            return true;
    return false;
}

float ScreenDecl::WeatherHours() const { return weather_hours > 0.f ? weather_hours : g_usual_screen->weather_hours; }
float CursorDecl::Size() const { return size > 0.f ? size : g_usual_cursor->size; }

const CursorDecl* ShownCursor()
{
    const auto& modules = Modules();
    for (auto it = modules.rbegin(); it != modules.rend(); ++it)
        if (it->cursor.picture.kind != ScreenLayer::Empty && ModuleApplies(*it))
            return &it->cursor;
    return nullptr;
}

bool ModuleApplies(const Module& m)
{
    if (m.disabled)
        return false;
    // "*" opts out of gating: the module's level work lands in every game
    if (m.mode == "*")
        return true;
    // a stock new game has no active modes, and a campaign must not inherit props
    // that were never made for it
    const bool plain = st().active_modes.empty();
    // a module that BRINGS a mode is for that mode, and for the ones it names beside it
    for (const ProvidedMode& p : m.provides_modes)
        if (ModeActive(p.id.c_str()))
            return true;
    // no mode at all = built for the ORDINARY game, unless it only brings its own
    if (m.modes.empty())
        return m.provides_modes.empty() && plain;
    for (const xr_string& id : m.modes)
        if (id == PlainMode ? plain : ModeActive(id.c_str()))
            return true;
    return false;
}

bool ModuleRunsIn(const Module& m, pcstr mode_id)
{
    const xr_string wanted = mode_id ? xr_lowered(mode_id) : xr_string();
    if (m.mode == "*")
        return true;
    for (const ProvidedMode& p : m.provides_modes)
        if (p.id == wanted)
            return true;
    if (m.modes.empty())
        return m.provides_modes.empty() && wanted.empty();
    for (const xr_string& id : m.modes)
        if (id == PlainMode ? wanted.empty() : id == wanted)
            return true;
    return false;
}

const Module* ModeProvider(pcstr mode_id)
{
    if (!mode_id || !mode_id[0])
        return nullptr;
    const xr_string wanted = xr_lowered(mode_id);
    for (const Module& m : st().modules)
        if (!m.disabled)
            for (const ProvidedMode& p : m.provides_modes)
                if (p.id == wanted)
                    return &m;
    return nullptr;
}

bool ModeOffered(const Module& m, size_t index)
{
    xr_vector<const Module*> owners;
    const auto declared = mode_declarations(owners);
    for (size_t i = 0; i < owners.size(); ++i)
        if (owners[i] == &m)
            return index < declared[i].size() && declared[i][index].counts;
    return false;
}

void SetMaterialResolver(MaterialResolver resolver) { st().material_resolver = resolver; }

u16 ResolveMaterial(pcstr material_name)
{
    const MaterialResolver resolver = st().material_resolver;
    return resolver ? resolver(material_name) : u16(-1);
}

bool ReadIniRecords(pcstr physical_path, xr_vector<IniRecord>& out)
{
    RawFile raw;
    if (!read_raw(physical_path, raw))
        return false;
    parse_plain_ini(raw.data, [&out](pcstr section, pcstr key, pcstr value)
    {
        IniRecord record;
        record.section = section;
        record.key = key;
        record.value = value;
        out.emplace_back(std::move(record));
    });
    return true;
}

bool MatchesMask(pcstr mask, pcstr name)
{
    pcstr star_mask = nullptr;
    pcstr star_name = nullptr;
    while (*name)
    {
        if (*mask == '*')
        {
            star_mask = ++mask;
            star_name = name;
            continue;
        }
        if (*mask == '?' || tolower(u8(*mask)) == tolower(u8(*name)))
        {
            ++mask;
            ++name;
            continue;
        }
        if (!star_mask)
            return false;
        mask = star_mask;
        name = ++star_name;
    }
    while (*mask == '*')
        ++mask;
    return !*mask;
}

void ListFiles(pcstr dir, pcstr mask, xr_vector<xr_string>& out)
{
    for (const Platform::FolderEntry& entry : Platform::folder_entries(DiskName(dir)))
        if (!entry.folder && !tooling_entry(entry) && MatchesMask(mask, entry.name.c_str()))
            out.emplace_back(xr_string(dir) + entry.name.c_str());
    std::sort(out.begin(), out.end());
}

namespace
{
void list_relative(const xr_string& root, const xr_string& rel, pcstr mask, bool recursive, xr_vector<xr_string>& out)
{
    for (const Platform::FolderEntry& entry : Platform::folder_entries(DiskName((root + rel).c_str())))
    {
        if (tooling_entry(entry))
            continue;
        const xr_string name = rel + entry.name.c_str();
        if (!entry.folder)
        {
            if (MatchesMask(mask, entry.name.c_str()))
                out.push_back(name);
        }
        else if (recursive)
            list_relative(root, name + DELIMITER, mask, recursive, out);
    }
}
} // namespace

void ListFilesRelative(pcstr dir, pcstr mask, bool recursive, xr_vector<xr_string>& out)
{
    if (!dir || !dir[0] || !mask || !mask[0])
        return;
    list_relative(dir, xr_string(), mask, recursive, out);
    std::sort(out.begin(), out.end(), PathOrderLess);
}

bool PathOrderLess(const xr_string& left, const xr_string& right)
{
    const auto key = [](char c) -> u8
    {
        if (c == '\\')
            return u8('/');
        return c >= 'A' && c <= 'Z' ? u8(c - 'A' + 'a') : u8(c);
    };
    const size_t n = std::min(left.size(), right.size());
    for (size_t i = 0; i < n; ++i)
    {
        const u8 a = key(left[i]), b = key(right[i]);
        if (a != b)
            return a < b;
    }
    return left.size() < right.size();
}

void PushLtxFile(pcstr physical_path) { reading.push_back({LayerOfPath(physical_path), physical_path}); }

void PopLtxFile()
{
    if (!reading.empty())
        reading.pop_back();
}

pcstr CurrentLtxFile() { return reading.empty() || !reading.back().file ? "" : reading.back().file; }

const Module* ModuleOfLayer(u16 layer)
{
    if (!layer)
        return nullptr;
    for (const Module& m : st().modules)
        if (!m.disabled && m.layer == layer)
            return &m;
    return nullptr;
}

u16 CurrentLtxLayer() { return reading.empty() ? 0 : reading.back().layer; }

void NoteSectionCreated(const CInifile& ini, const shared_str& section, u16 layer)
{
    if (!section)
        return;
    if (&ini != pSettings)
    {
        // a config read by name: what a `#file` patch made there, by the file it was opened as
        if (!ini.xms_files().empty())
            NoteFileSectionCreated(ini.xms_files().front().c_str(), section.c_str(), layer);
        return;
    }
    if (layer)
        st().section_origin[section] = layer;
    else
        st().section_origin.erase(section);
}

const Module* ModuleOfSection(const shared_str& section)
{
    const auto& origins = st().section_origin;
    if (!section || origins.empty())
        return nullptr;
    const auto found = origins.find(section);
    return found == origins.end() ? nullptr : ModuleOfLayer(found->second);
}

bool LtxMergeEnabled() { return st().ltx_merge; }
void SetLtxMergeEnabled(bool enabled) { st().ltx_merge = enabled; }
} // namespace XMS
