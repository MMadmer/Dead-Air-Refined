// Copyright (c) 2026 Grizzly
// Released under the MIT licence, see License.txt

#include "pch_script.h"

#include "run/life_decisions.h"
#include "run/life_lua.h"

#include "xrCore/Tuning.h"
#include "xrEngine/device.h"
#include "xrScriptEngine/script_text.hpp"

#include <algorithm>
#include <cstdlib>
#include <format>
#include <optional>
#include <span>
#include <utility>

namespace LifeDecisions
{
namespace
{
constexpr pcstr data_file = "dead_air_x64_life_decisions.ltx";
constexpr pcstr decision_names[]{"squad_turn", "squad_goal", "may_go", "how_good", "place_turn", "job", "road",
    "online_border", "place_owner", "far_fight", "emission", "news", "sale_of_people", "task_target"};
static_assert(std::size(decision_names) == size_t(Decision::Count));

struct Pace
{
    u32 all_within;

    void Read(const Tuning::Section& in) { in(all_within, "all_within", 1); }
};
const Tuning::Table<Pace> g_pace{"engine_life_pace_decisions"};

// A name of the scripts with the function of the base content that stood there.
struct Name
{
    xr_string name;            // "<script>.<class>:<method>"
    xr_vector<xr_string> path; // the same in its parts
    int base = LUA_NOREF;
    bool replaced = false; // by somebody, since then
};

struct Judged
{
    u32 name = 0;
    xr_vector<u32> reached; // itself among them
};

struct Row
{
    xr_vector<xr_string> functions;
    xr_string install; // the script of the life that puts its own there
    xr_set<xr_string> asked;

    xr_vector<Judged> judged; // when the life decides
    bool held = false;
    xr_string holder;
};

struct State
{
    bool settled = false;
    bool watched = false;
    xr_set<xr_string> scripts; // whose texts are compared
    xr_set<xr_string> life;    // its own scripts, in small letters
    xr_map<xr_string, xr_vector<u64>> texts;
    Row rows[size_t(Decision::Count)];
    xr_map<xr_string, std::pair<Row, bool>> repairs; // whether it is the text of the base content

    xr_vector<Name> names;
    xr_map<xr_string, u32> numbers;
    size_t looked_at = 0;
    u32 looked = 0;
};
State state;

// Why a function is not the one of the base content.
struct Reason
{
    xr_string where; // "file:line"
    xr_string name;
    pcstr why = nullptr; // none: it is
};

// ---- the data -------------------------------------------------------------------------------------------------------

xr_vector<xr_string> list_of(const pcstr values)
{
    xr_vector<xr_string> list;
    for (int i = 0, count = _GetItemCount(values); i < count; ++i)
    {
        if (xr_string item; _GetItem(values, i, item) && !item.empty())
            list.push_back(std::move(item));
    }
    return list;
}

xr_vector<xr_string> list_of(CInifile::Sect& section, const pcstr key)
{
    if (pcstr values = nullptr; section.line_exist(key, &values) && values)
        return list_of(values);
    return {};
}

xr_string script_of(const std::string_view function) { return xr_string(function.substr(0, function.find('.'))); }

// Every item with a name, whether or not a value follows it.
template <typename Take>
void read_section(const CInifile& file, const pcstr section, const Take& take)
{
    if (!file.section_exist(section))
        return;
    for (const CInifile::Item& item : file.r_section(section).Data)
    {
        if (item.first.c_str())
            take(item.first.c_str(), item.second.c_str() ? item.second.c_str() : "");
    }
}

void add_asked(xr_set<xr_string>& asked, const xr_vector<xr_string>& names)
{
    for (const xr_string& name : names)
        asked.insert(ScriptText::Plain(name));
}

// Without the file no text is known, and every decision is held.
void read_data()
{
    string_path path;
    FS.update_path(path, "$game_config$", data_file);
    if (!FS.exist(path))
        return;
    const CInifile file(path);

    xr_set<xr_string> asked;
    read_section(file, "asked", [&](const pcstr name, pcstr) { asked.insert(ScriptText::Plain(name)); });
    read_section(file, "life", [](const pcstr name, pcstr) { state.life.insert(xr_lowered(name)); });
    read_section(file, "texts", [](const pcstr name, const pcstr digests) {
        state.scripts.insert(script_of(name));
        xr_vector<u64>& texts = state.texts[ScriptText::Plain(name)];
        for (const xr_string& digest : list_of(digests))
            texts.push_back(std::strtoull(digest.c_str(), nullptr, 16));
    });
    for (size_t i = 0; i < std::size(decision_names); ++i)
    {
        if (!file.section_exist(decision_names[i]))
            continue;
        CInifile::Sect& section = file.r_section(decision_names[i]);
        Row& row = state.rows[i];
        row.functions = list_of(section, "functions");
        row.asked = asked;
        add_asked(row.asked, list_of(section, "asks"));
        if (const xr_vector<xr_string> install = list_of(section, "install"); !install.empty())
            row.install = install.front();
        for (const xr_string& function : row.functions)
            state.scripts.insert(script_of(function));
    }
    read_section(file, "repairs", [&](const pcstr function, const pcstr asks) {
        Row& row = state.repairs[ScriptText::Plain(function)].first;
        row.functions = {function};
        row.asked = asked;
        add_asked(row.asked, list_of(asks));
        state.scripts.insert(script_of(function));
    });
}

// ---- the machine ----------------------------------------------------------------------------------------------------

lua_State* machine() { return GEnv.ScriptEngine ? GEnv.ScriptEngine->lua() : nullptr; }

// Both run protected: a class of the scripts has no answer but an error for a name it has not.
int get_by_path(lua_State* L)
{
    const int parts = lua_gettop(L);
    lua_pushvalue(L, LUA_GLOBALSINDEX);
    for (int part = 1; part <= parts; ++part)
    {
        lua_pushvalue(L, part);
        lua_gettable(L, -2);
    }
    return 1;
}

int set_by_path(lua_State* L) // the parts, then the value
{
    const int value = lua_gettop(L);
    lua_pushvalue(L, LUA_GLOBALSINDEX);
    for (int part = 1; part < value - 1; ++part)
    {
        lua_pushvalue(L, part);
        lua_gettable(L, -2);
    }
    lua_pushvalue(L, value - 1);
    lua_pushvalue(L, value);
    lua_settable(L, -3);
    return 0;
}

// The value under a name onto the stack, nil when there is none. A script is loaded when it is first named.
void push_value(lua_State* L, const std::span<const xr_string> path)
{
    lua_pushcfunction(L, &get_by_path);
    for (const xr_string& part : path)
        lua_pushlstring(L, part.data(), part.size());
    if (lua_pcall(L, int(path.size()), 1, 0))
    {
        lua_pop(L, 1);
        lua_pushnil(L);
    }
}

void put_base_back(lua_State* L, const Name& name)
{
    lua_pushcfunction(L, &set_by_path);
    for (const xr_string& part : name.path)
        lua_pushlstring(L, part.data(), part.size());
    lua_rawgeti(L, LUA_REGISTRYINDEX, name.base);
    if (lua_pcall(L, int(name.path.size()) + 1, 0, 0))
        lua_pop(L, 1);
}

struct Origin
{
    xr_string script; // in small letters, empty when it comes from no file
    xr_string where;  // "file:line"
    u32 line = 0;
};

// Where the function on the top of the stack was written; nothing for one of the engine and for what is no function.
std::optional<Origin> origin(lua_State* L)
{
    if (!lua_isfunction(L, -1) || lua_iscfunction(L, -1))
        return std::nullopt;
    lua_Debug about{};
    lua_pushvalue(L, -1);
    lua_getinfo(L, ">S", &about);

    Origin from;
    from.line = u32(std::max(about.linedefined, 0));
    if (about.source && about.source[0] == '@')
    {
        std::string_view file = about.source + 1;
        file.remove_prefix(file.find_last_of("\\/") + 1); // none: the whole of it
        from.where = file;
        from.script = xr_lowered(file.substr(0, file.rfind('.')));
    }
    else
        from.where = about.short_src;
    from.where += std::format(":{}", from.line).c_str();
    return from;
}

xr_string where_written(const std::string_view name, const u32 line)
{
    return script_of(name) + std::format(".script:{}", line).c_str();
}

xr_vector<xr_string> parts_of(const std::string_view name)
{
    xr_vector<xr_string> parts;
    for (size_t begin = 0; begin <= name.size();)
    {
        const size_t end = std::min(name.find_first_of(".:", begin), name.size());
        parts.emplace_back(name.substr(begin, end - begin));
        begin = end + 1;
    }
    return parts;
}

enum class Stands : u8
{
    Base,
    Life,
    Other
};

// The value stays on the stack.
Stands look(lua_State* L, const Name& name)
{
    push_value(L, name.path);
    lua_rawgeti(L, LUA_REGISTRYINDEX, name.base);
    const bool same = lua_rawequal(L, -1, -2) != 0;
    lua_pop(L, 1);
    if (same)
        return Stands::Base;
    const std::optional<Origin> from = origin(L);
    return from && state.life.contains(from->script) ? Stands::Life : Stands::Other;
}

bool is_other(lua_State* L, const u32 name)
{
    const bool other = look(L, state.names[name]) == Stands::Other;
    lua_pop(L, 1);
    return other;
}

// ---- the comparison -------------------------------------------------------------------------------------------------

// The function that stands under the name is the one of the text: it goes among those that are watched.
Reason judge_value(lua_State* L, const xr_string& name, const u32 line, xr_vector<u32>& reached)
{
    const xr_string plain = ScriptText::Plain(name);
    const auto known = state.numbers.find(plain);
    if (known != state.numbers.end())
    {
        reached.push_back(known->second);
        return {};
    }

    const xr_vector<xr_string> path = parts_of(name);
    push_value(L, path);
    const std::optional<Origin> from = origin(L);
    // What the life itself put there in this machine stands for the function it was put in the place of.
    const bool own = from && state.life.contains(from->script);
    if (!from || (!own && (from->script != xr_lowered(path.front()) || from->line != line)))
    {
        lua_pop(L, 1);
        return {from ? from->where : where_written(name, line), name,
            from ? "another function stands there" : "no function of the scripts stands there"};
    }
    const u32 number = u32(state.names.size());
    Name& made = state.names.emplace_back();
    made.name = name;
    made.path = path;
    made.base = luaL_ref(L, LUA_REGISTRYINDEX);
    state.numbers.emplace(plain, number);
    reached.push_back(number);
    return {};
}

Reason judge(lua_State* L, const xr_string& function, const Row& row, xr_vector<u32>& reached)
{
    const ScriptText::Library& library = ScriptText::Loaded();
    xr_vector<xr_string> names;
    if (!library.digest(function.c_str(), &names, row.asked) && names.empty())
        return {where_written(function, 0), function, "its script holds no such function"};
    for (const xr_string& name : names)
    {
        const ScriptText::Script::Function& text = *library.function(name.c_str());
        if (text.undecidable)
            return {where_written(name, text.line), name, "its text does not tell what stands there"};
        const auto accepted = state.texts.find(ScriptText::Plain(name));
        if (accepted == state.texts.end() || std::ranges::find(accepted->second, text.own) == accepted->second.end())
            return {where_written(name, text.line), name, "its text is not that of the base content"};
        if (text.data || text.local)
            continue;
        if (Reason reason = judge_value(L, name, text.line, reached); reason.why)
            return reason;
    }
    return {};
}

Reason judge(lua_State* L, Row& row)
{
    if (row.functions.empty())
        return {data_file, "its row", "it is missing"};
    for (const xr_string& function : row.functions)
    {
        Judged judged;
        if (Reason reason = judge(L, function, row, judged.reached); reason.why)
            return reason;
        const auto number = state.numbers.find(ScriptText::Plain(function));
        if (number == state.numbers.end())
            return {where_written(function, 0), function, "it is a value and no function"};
        judged.name = number->second;
        row.judged.push_back(std::move(judged));
    }
    return {};
}

void hold(const size_t decision, const Reason& reason)
{
    Row& row = state.rows[decision];
    row.held = true;
    row.holder = reason.where;
    Msg("* [LIFE] %s is decided by a script: %s, because of %s: %s", decision_names[decision], reason.where.c_str(),
        reason.name.c_str(), reason.why);
}

// Somebody put another function under a name since. What the life put in the place of a function that reaches the name
// goes, so that the function is asked as it is now; one that was itself replaced leads on to whatever it wraps.
void take_back(lua_State* L, const Row& row, const u32 name)
{
    for (const Judged& judged : row.judged)
    {
        if (judged.name == name || std::ranges::find(judged.reached, name) == judged.reached.end())
            continue;
        const Stands stands = look(L, state.names[judged.name]);
        lua_pop(L, 1);
        if (stands == Stands::Life)
            put_base_back(L, state.names[judged.name]);
    }
}

void replaced(lua_State* L, const u32 number)
{
    Name& name = state.names[number];
    name.replaced = true;
    push_value(L, name.path);
    const std::optional<Origin> from = origin(L);
    lua_pop(L, 1);
    const Reason reason{from ? from->where : script_of(name.name) + ".script", name.name,
        from ? "another function was put there" : "the function was taken away"};
    for (size_t i = 0; i < std::size(state.rows); ++i)
    {
        const Row& row = state.rows[i];
        const bool reaches = std::ranges::any_of(row.judged, [number](const Judged& judged) {
            return std::ranges::find(judged.reached, number) != judged.reached.end();
        });
        if (row.held || !reaches)
            continue;
        hold(i, reason);
        take_back(L, row, number);
    }
}

void install(lua_State* L)
{
    for (size_t i = 0; i < std::size(state.rows); ++i)
    {
        const Row& row = state.rows[i];
        if (row.held || row.install.empty() || LifeLua::Do((row.install + ".install").c_str(), decision_names[i]))
            continue;
        // A part of it may stand there already.
        for (const Judged& judged : row.judged)
        {
            if (look(L, state.names[judged.name]) == Stands::Life)
                put_base_back(L, state.names[judged.name]);
            lua_pop(L, 1);
        }
        hold(i, {row.install + ".script", row.install + ".install", "the life could not put its own there"});
    }
}
} // namespace

void Begin()
{
    state = State();
    read_data();
    const xr_vector<xr_string> scripts(state.scripts.begin(), state.scripts.end());
    ScriptText::Keep(scripts);
}

void Settle()
{
    lua_State* const L = machine();
    if (!L)
        return;
    state.watched = true;
    state.looked = Device.dwTimeContinual;
    if (std::exchange(state.settled, true))
        return;

    for (const xr_string& script : state.scripts)
    {
        push_value(L, {&script, 1});
        lua_pop(L, 1);
    }
    for (auto& [function, repair] : state.repairs)
        repair.second = !judge(L, repair.first).why;
    for (size_t i = 0; i < std::size(state.rows); ++i)
    {
        if (const Reason reason = judge(L, state.rows[i]); reason.why)
            hold(i, reason);
    }
    install(L);
}

void End() { state.watched = false; }

pcstr NameOf(const Decision decision) { return decision_names[size_t(decision)]; }

bool HeldByScript(const Decision decision)
{
    if (!state.settled)
        Settle();
    return state.rows[size_t(decision)].held;
}

pcstr Holder(const Decision decision) { return state.rows[size_t(decision)].holder.c_str(); }

bool IsBase(const pcstr function)
{
    if (!state.settled)
        Settle();
    const auto found = state.repairs.find(ScriptText::Plain(function));
    lua_State* const L = machine();
    if (found == state.repairs.end() || !found->second.second || !L)
        return false;
    const Judged& judged = found->second.first.judged.front();
    const Stands stands = look(L, state.names[judged.name]);
    lua_pop(L, 1);
    return stands == Stands::Base &&
        std::ranges::none_of(judged.reached, [L](const u32 name) { return is_other(L, name); });
}

void Watch()
{
    lua_State* const L = machine();
    if (!state.watched || state.names.empty() || !L)
        return;
    const u32 passed = Device.dwTimeContinual - std::exchange(state.looked, Device.dwTimeContinual);
    const size_t all = state.names.size();
    const size_t looks = std::min(all, all * passed / g_pace->all_within + 1);
    for (size_t i = 0; i < looks; ++i)
    {
        state.looked_at = (state.looked_at + 1) % all;
        if (!state.names[state.looked_at].replaced && is_other(L, u32(state.looked_at)))
            replaced(L, u32(state.looked_at));
    }
}
} // namespace LifeDecisions

struct LifeDecisionsExport
{
    DECLARE_SCRIPT_REGISTER_FUNCTION();
};

void LifeDecisionsExport::script_register(lua_State*) { LifeDecisions::Begin(); }
