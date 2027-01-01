// Copyright (c) 2026 Grizzly
// Released under the MIT licence, see License.txt
//
// The scripts of the life (docs/dead-air/LIFE.md, 4) as they are shipped, in the game's own script
// machine over an invented game: base scripts of the interface the facades stand in, which write down what is asked of
// them, and a small world. What the engine and the scripts call of each other is compared as text. With a game, or a
// folder that holds its scripts, the same names are looked for in the scripts of that edition.

#include "Common/Common.hpp"
#include "xrEngine/stdafx.h"

#include "xrGame/run/life_lua.h"
#include "xrScriptEngine/script_engine.hpp"
#include "xrScriptEngine/script_space.hpp"

#include "check.h"
#include "engine_data.h"

#include <algorithm>
#include <cctype>
#include <cstring>
#include <filesystem>
#include <fstream>
#include <initializer_list>
#include <iterator>
#include <map>
#include <memory>
#include <optional>
#include <set>
#include <source_location>
#include <sstream>
#include <string>
#include <string_view>
#include <system_error>
#include <utility>
#include <vector>

namespace
{
namespace fs = std::filesystem;

constexpr const char* facade_scripts[]{"dead_air_x64_life", "dead_air_x64_life_acts", "dead_air_x64_life_air",
    "dead_air_x64_life_births", "dead_air_x64_life_bodies", "dead_air_x64_life_day", "dead_air_x64_life_goods",
    "dead_air_x64_life_word", "dead_air_x64_life_zone"};

// What an install puts its own function in the place of. Parameters without the object of a method.
struct Replaced
{
    const char* decision;
    const char* script;
    const char* owner; // the class, or nothing
    const char* function;
    int parameters;
    bool asks = false; // it asks the one that stood there, whosoever that was
};

constexpr Replaced replaced_functions[]{
    {"squad_turn", "sim_squad_scripted", "sim_squad_scripted", "update", 0},
    {"squad_goal", "sim_squad_scripted", "sim_squad_scripted", "generic_update", 0},
    {"squad_goal", "sim_board", "simulation_board", "get_squad_target", 1},
    {"may_go", "smart_terrain", "se_smart_terrain", "target_precondition", 3},
    {"how_good", "simulation_objects", "", "evaluate_prior", 2},
    {"online_border", "sim_squad_scripted", "sim_squad_scripted", "can_switch_online", 0},
    {"online_border", "sim_squad_scripted", "sim_squad_scripted", "can_switch_offline", 0},
    {"far_fight", "sim_squad_fighting", "", "CheckFight", 2},
    {"place_turn", "smart_terrain", "se_smart_terrain", "update", 0},
    {"place_owner", "smart_terrain", "se_smart_terrain", "check_smart_faction", 0},
    {"job", "smart_terrain", "se_smart_terrain", "select_npc_job", 3},
    {"job", "smart_terrain", "se_smart_terrain", "switch_to_desired_job", 1},
    {"emission", "surge_manager", "CSurgeManager", "get_objects_to_kill", 0},
    {"emission", "surge_manager", "CSurgeManager", "delay_kill", 1, true},
    {"emission", "surge_manager", "CSurgeManager", "new_surge_time", 1, true},
    {"emission", "surge_manager", "CSurgeManager", "start", 1},
    {"emission", "psi_storm_manager", "CPsiStormManager", "turn_to_zombie", 2, true},
    {"emission", "psi_storm_manager", "CPsiStormManager", "start", 1, true},
    {"sale_of_people", "axr_trade_manager", "", "npc_trade_buy_sell", 1},
    {"news", "dynamic_news_manager", "DynamicNewsManager", "monster_on_respawn", 2},
    {"news", "dynamic_news_manager", "DynamicNewsManager", "npc_on_death_callback", 2},
    {"news", "dynamic_news_manager", "DynamicNewsManager", "monster_on_death_callback", 2},
    {"news", "dynamic_news_manager", "DynamicNewsManager", "DeathBySurge", 3},
    {"news", "dynamic_news_manager", "DynamicNewsManager", "FoundCorpse", 2},
    {"news", "dynamic_news_manager", "DynamicNewsManager", "FoundArtefact", 2},
    {"news", "dynamic_news_manager", "DynamicNewsManager", "FoundFood", 2},
    {"news", "dynamic_news_manager", "DynamicNewsManager", "FoundMedicine", 2},
    {"news", "dynamic_news_manager", "DynamicNewsManager", "BoughtItems", 3},
    {"news", "dynamic_news_manager", "DynamicNewsManager", "KillWounded", 3},
    {"news", "dynamic_news_manager", "DynamicNewsManager", "GossipBounty", 0},
    {"news", "dynamic_news_manager", "DynamicNewsManager", "GossipTaskRepeatTimeout", 1},
    {"news", "dynamic_news_manager", "DynamicNewsManager", "RadioInHeli", 2},
    {"task_target", "xr_effects", "", "drx_sl_setup_assault_local", 3},
    {"task_target", "xr_effects", "", "drx_sl_setup_assault_mutant", 3},
    {"task_target", "xr_effects", "", "drx_sl_setup_assault_zombied", 3},
    {"task_target", "xr_effects", "", "drx_sl_setup_bounty_hunt", 3},
    {"task_target", "xr_effects", "", "on_init_bounty_hunt", 3},
};

// ---- texts of programs ----------------------------------------------------------------------------------------------

fs::path repository() { return fs::path(GRIZZLY_TESTS_FOLDER) / ".." / ".."; }
fs::path shipped_data() { return repository() / "packaging" / "dead-air-x64" / "compatibility" / "gamedata"; }

std::string file_text(const fs::path& path)
{
    std::ifstream file(path, std::ios::binary);
    return {std::istreambuf_iterator<char>(file), {}};
}

bool in_name(const char c) { return std::isalnum(static_cast<unsigned char>(c)) || c == '_'; }
bool is_blank(const char c) { return std::isspace(static_cast<unsigned char>(c)) != 0; }

// A text without its comments, and which of its characters stand in a literal, the quotes among them.
struct Text
{
    std::string text;
    std::vector<bool> quoted;
};

Text without_comments(const std::string& source, const bool lua)
{
    Text result;
    result.text.reserve(source.size());
    result.quoted.reserve(source.size());
    size_t at = 0;
    const auto starts = [&](const std::string_view with) { return source.compare(at, with.size(), with) == 0; };
    const auto after = [&](const std::string_view what, const size_t from) {
        const size_t found = source.find(what, from);
        return found == std::string::npos ? source.size() : found + what.size();
    };
    const auto copy_to = [&](const size_t end, const bool quoted) {
        result.text.append(source, at, end - at);
        result.quoted.resize(result.text.size(), quoted);
        at = end;
    };
    while (at < source.size())
    {
        const char c = source[at];
        if (starts(lua ? "--[[" : "/*"))
            at = after(lua ? "]]" : "*/", at + 2);
        else if (starts(lua ? "--" : "//"))
            at = std::min(source.find('\n', at), source.size());
        else if (lua && starts("[["))
            copy_to(after("]]", at), true);
        else if (!lua && starts("R\""))
        {
            const size_t bracket = std::min(source.find('(', at), source.size());
            copy_to(after(")" + source.substr(at + 2, bracket - at - 2) + "\"", at), true);
        }
        // between digits of C++ the sign parts thousands
        else if (c == '"' || (c == '\'' && (lua || !at || !in_name(source[at - 1]))))
        {
            size_t end = at + 1;
            while (end < source.size() && source[end] != c && source[end] != '\n')
                end += source[end] == '\\' ? 2 : 1;
            copy_to(std::min(end + 1, source.size()), true);
        }
        else
            copy_to(at + 1, false);
    }
    return result;
}

Text script_text(const std::string& name)
{
    return without_comments(file_text(shipped_data() / "scripts" / (name + ".script")), true);
}

// Where the name stands in the code.
std::vector<size_t> uses_of(const Text& source, const std::string& name)
{
    std::vector<size_t> found;
    const std::string& text = source.text;
    for (size_t at = text.find(name); at != std::string::npos; at = text.find(name, at + name.size()))
    {
        const size_t end = at + name.size();
        if (!source.quoted[at] && (!at || !in_name(text[at - 1])) && (end == text.size() || !in_name(text[end])))
            found.push_back(at);
    }
    return found;
}

struct Word
{
    std::string text;
    size_t begin;
};

Word word_before(const std::string& text, size_t end)
{
    while (end && is_blank(text[end - 1]))
        --end;
    size_t begin = end;
    while (begin && (in_name(text[begin - 1]) || text[begin - 1] == ':'))
        --begin;
    return {text.substr(begin, end - begin), begin};
}

// The last sign before a place that is no space.
char sign_before(const std::string& text, size_t end)
{
    while (end && is_blank(text[end - 1]))
        --end;
    return end ? text[end - 1] : '\0';
}

// The names of a list "a, b, c" that begins here; `at` is left behind it.
std::vector<std::string> names_at(const std::string& text, size_t& at)
{
    std::vector<std::string> names;
    const auto skip = [&] {
        while (at < text.size() && (text[at] == ' ' || text[at] == '\t'))
            ++at;
    };
    for (;;)
    {
        skip();
        const size_t begin = at;
        while (at < text.size() && in_name(text[at]))
            ++at;
        if (at == begin)
            return names;
        names.push_back(text.substr(begin, at - begin));
        skip();
        if (at == text.size() || text[at] != ',')
            return names;
        ++at;
    }
}

// The bracket of the call a place stands in.
size_t bracket_before(const Text& source, const size_t place)
{
    int depth = 0;
    for (size_t i = place; i-- > 0;)
    {
        const char c = source.text[i];
        if (source.quoted[i])
            continue;
        if (c == ')' || c == ']' || c == '}')
            ++depth;
        else if (c == '(' || c == '[' || c == '{')
        {
            if (!depth)
                return c == '(' ? i : std::string::npos;
            --depth;
        }
        else if (c == ';' && !depth)
            break;
    }
    return std::string::npos;
}

int count_arguments(const Text& source, const size_t bracket)
{
    int depth = 0, commas = 0;
    bool any = false;
    for (size_t i = bracket; i < source.text.size(); ++i)
    {
        const char c = source.text[i];
        const bool code = !source.quoted[i];
        if (code && (c == '(' || c == '[' || c == '{'))
            ++depth;
        else if (code && (c == ')' || c == ']' || c == '}'))
        {
            if (!--depth)
                return any ? commas + 1 : 0;
        }
        else if (code && c == ',' && depth == 1)
            ++commas;
        any = any || (i > bracket && !is_blank(c));
    }
    return -1;
}

struct Call
{
    std::string file;
    std::string function;
    int arguments; // below nought: it cannot be told
};

// The functions of the scripts of the life that a file of the engine calls by name.
void add_calls(const std::string& file, const Text& source, std::vector<Call>& calls)
{
    // what stands before the arguments of the script
    static const std::map<std::string, int> own_arguments{
        {"LifeLua::Do", 1}, {"LifeLua::Ask", 2}, {"LifeLua::Truth", 2}, {"LifeLua::Number", 2}};
    constexpr std::string_view start = "\"dead_air_x64_life";
    const std::string& text = source.text;
    for (size_t at = text.find(start); at != std::string::npos; at = text.find(start, at + 1))
    {
        const std::string function = text.substr(at + 1, text.find('"', at + 1) - at - 1);
        if (!function.contains('.') || function.ends_with(".ltx") || function.ends_with(".script"))
            continue;

        std::vector<size_t> places{at};
        if (sign_before(text, at) == '=')
        {
            const Word constant = word_before(text, text.rfind('=', at));
            places = uses_of(source, constant.text);
            std::erase(places, constant.begin);
            CHECK(!places.empty(), "%s: nobody uses %s", file.c_str(), constant.text.c_str());
        }
        for (const size_t place : places)
        {
            const size_t bracket = bracket_before(source, place);
            const Word caller = bracket == std::string::npos ? Word{} : word_before(text, bracket);
            if (const auto known = own_arguments.find(caller.text); known != own_arguments.end())
                calls.push_back({file, function, count_arguments(source, bracket) - known->second});
            else if (!caller.text.empty() && text.contains(caller.text + "(const pcstr function, const Arguments&..."))
                calls.push_back({file, function, count_arguments(source, bracket) - 1});
            else if (!caller.text.empty() && sign_before(text, caller.begin) == '>') // CScriptFunction<...> name(
            {
                for (const size_t use : uses_of(source, caller.text))
                {
                    const size_t opens = use + caller.text.size();
                    if (use != caller.begin && opens < text.size() && text[opens] == '(')
                        calls.push_back({file, function, count_arguments(source, opens)});
                }
            }
            else
                calls.push_back({file, function, -1});
        }
    }
}

// The sources of the engine that have to do with the scripts of the life.
std::map<std::string, Text> engine_sources()
{
    std::map<std::string, Text> sources;
    std::error_code error;
    const fs::path folder = repository() / "src" / "xrGame";
    for (const auto& entry : fs::recursive_directory_iterator(folder, error))
    {
        const fs::path extension = entry.path().extension();
        if (extension != ".cpp" && extension != ".h")
            continue;
        if (const std::string text = file_text(entry.path());
            text.contains("\"dead_air_x64_life") || text.contains("\"life_engine\""))
            sources.emplace(entry.path().lexically_relative(folder).generic_string(), without_comments(text, false));
    }
    return sources;
}

// The lines of a script from their first sign on.
std::vector<std::string> lines_of(const Text& script)
{
    std::vector<std::string> lines;
    std::istringstream text(script.text);
    for (std::string line; std::getline(text, line);)
        lines.push_back(line.substr(std::min(line.find_first_not_of(" \t\r"), line.size())));
    return lines;
}

// The functions of a script with the number of their parameters: "install", "camp:choose".
std::map<std::string, int> functions_of(const Text& script)
{
    std::map<std::string, int> functions;
    constexpr std::string_view word = "function ";
    for (const std::string& line : lines_of(script))
    {
        const size_t bracket = line.find('(');
        if (!line.starts_with(word) || bracket == std::string::npos)
            continue;
        std::string name = line.substr(word.size(), bracket - word.size());
        std::erase_if(name, is_blank);
        std::ranges::replace(name, '.', ':');
        size_t first = bracket + 1;
        functions.emplace(name, int(names_at(line, first).size()));
    }
    return functions;
}

// What other scripts can read of it by name: its functions, classes and values.
std::set<std::string> names_of(const Text& script)
{
    std::set<std::string> names;
    for (std::string line : lines_of(script))
    {
        if (line.starts_with("local function "))
            line.erase(0, std::string_view("local ").size());
        size_t at = 0;
        if (line.starts_with("function "))
        {
            at = std::string_view("function ").size();
            const std::vector<std::string> name = names_at(line, at);
            if (name.size() == 1 && at < line.size() && line[at] == '(')
                names.insert(name.front());
        }
        else if (line.starts_with("class"))
        {
            const size_t quote = line.find('"'), end = line.find('"', quote + 1);
            if (quote != std::string::npos && end != std::string::npos)
                names.insert(line.substr(quote + 1, end - quote - 1));
        }
        else if (const std::vector<std::string> values = names_at(line, at);
            at < line.size() && line[at] == '=' && line.compare(at, 2, "==") != 0)
            names.insert(values.begin(), values.end());
    }
    return names;
}

// The names a script keeps to itself, wherever in it.
std::set<std::string> locals_of(const Text& script)
{
    std::set<std::string> names;
    const auto add = [&](size_t at) {
        for (const std::string& name : names_at(script.text, at))
            names.insert(name);
    };
    for (const std::string_view word : {"local", "for"})
    {
        for (const size_t use : uses_of(script, std::string(word)))
            add(use + word.size());
    }
    for (const size_t use : uses_of(script, "function"))
    {
        if (const size_t bracket = script.text.find('(', use); bracket != std::string::npos)
            add(bracket + 1);
    }
    return names;
}

// Every "one.other" of a script.
std::set<std::pair<std::string, std::string>> references_of(const Text& script)
{
    std::set<std::pair<std::string, std::string>> references;
    const std::string& text = script.text;
    for (size_t dot = text.find('.'); dot != std::string::npos; dot = text.find('.', dot + 1))
    {
        size_t begin = dot, end = dot + 1;
        while (begin && in_name(text[begin - 1]))
            --begin;
        while (end < text.size() && in_name(text[end]))
            ++end;
        const bool of_another = begin && (text[begin - 1] == '.' || text[begin - 1] == ':');
        const bool of_a_number = text[begin] >= '0' && text[begin] <= '9';
        if (!script.quoted[dot] && begin < dot && end > dot + 1 && !of_another && !of_a_number)
            references.emplace(text.substr(begin, dot - begin), text.substr(dot + 1, end - dot - 1));
    }
    return references;
}

using Rows = std::map<std::string, std::map<std::string, std::string>>;

std::string trimmed(const std::string& text)
{
    const size_t begin = text.find_first_not_of(" \t\r"), end = text.find_last_not_of(" \t\r");
    return begin == std::string::npos ? std::string() : text.substr(begin, end - begin + 1);
}

// The sections of a data file.
Rows rows_of(const std::string& text)
{
    Rows rows;
    std::string section;
    std::istringstream lines(text);
    for (std::string line; std::getline(lines, line);)
    {
        line = trimmed(line.substr(0, line.find(';')));
        if (line.starts_with('['))
            section = line.substr(1, line.find(']') - 1);
        else if (!line.empty())
        {
            const size_t equals = std::min(line.find('='), line.size());
            rows[section][trimmed(line.substr(0, equals))] =
                equals == line.size() ? std::string() : trimmed(line.substr(equals + 1));
        }
    }
    return rows;
}

std::string full_name(const Replaced& row, const char* const between)
{
    return std::string(row.script) + "." + (*row.owner ? std::string(row.owner) + between : "") + row.function;
}

// What is wrong with the base scripts for a facade; `text_of` answers with the text of a script, or with nothing.
template <typename TextOf>
void compare_with_base(const TextOf& text_of)
{
    for (const Replaced& row : replaced_functions)
    {
        const std::string name = full_name(row, ":");
        const std::optional<Text> script = text_of(row.script);
        CHECK(script.has_value(), "there is no script for %s", name.c_str());
        if (!script)
            continue;
        const std::map<std::string, int> functions = functions_of(*script);
        const auto function = functions.find(name.substr(name.find('.') + 1));
        CHECK(function != functions.end() && function->second == row.parameters, "%s has %d parameters", name.c_str(),
            function == functions.end() ? -1 : function->second);
    }
}
} // namespace

// ---- the invented game ----------------------------------------------------------------------------------------------

namespace
{
using Scripts = std::map<std::string, std::string>;

// What the engine gives to scripts, the world, and what is written down of it: steps, and lines of the log. `life`
// is what the life answers, `knobs` what the base scripts do.
constexpr const char* facade_globals = R"lua(
steps, lines, knobs = {}, {}, {}
life = { goals = {}, stays = {}, held = {}, marks = {}, places = {}, columns = {}, camps = {}, spared = {},
	spared_people = {}, seats = {}, wishes = {}, does = {}, interval = 1, word_ready = false, lives = false }

local function named(value)
	local kind = type(value)
	if kind ~= "table" and kind ~= "userdata" then return tostring(value) end
	return value.tag or kind
end

function step(what, ...)
	for i = 1, select("#", ...) do what = what .. " " .. named((select(i, ...))) end
	steps[#steps + 1] = what
end

local function emptied(list)
	local text = table.concat(list, "; ")
	for i = #list, 1, -1 do list[i] = nil end
	return text
end

-- What was done, and what was said, since the last question.
function taken() return emptied(steps) end
function said() return emptied(lines) end

-- As that of the game: %s alone.
function printf(text, ...)
	local values, number = { ... }, 0
	lines[#lines + 1] = string.gsub(text, "%%s", function()
		number = number + 1
		return tostring(values[number])
	end)
end

function SendScriptCallback(name, ...) axr_main.make_callback(name, ...) end
function RegisterScriptCallback(name, func) axr_main.callback_set(name, func) end
function has_alife_info(name) return knobs[name] == true end
function get_object_story_id(id) return nil end
function empty_table(list) for key in pairs(list or {}) do list[key] = nil end end
function LoadScheme(script, scheme) step("LoadScheme", scheme) end
function xms_native_dialog_register(name, func) step("dialog", name, func) end

-- ---- time and place
clock = { ms = 100000, s = 0 }
function time_global() return clock.ms end

local Moment = {}
Moment.__index = Moment
Moment.__sub = function(one, span) return moment(one.s - span.s) end
function Moment:diffSec(other) return self.s - other.s end
function Moment:setHMS(h, m, s) self.s = h * 3600 + m * 60 + s end
function moment(s) return setmetatable({ s = s }, Moment) end
game = {
	get_game_time = function() return moment(clock.s) end,
	CTime = function() return moment(0) end,
}

local Point = {}
Point.__index = Point
function Point:distance_to(other) return math.abs(self.x - other.x) end
function Point:distance_to_sqr(other) return (self.x - other.x) ^ 2 end
function at(x) return setmetatable({ x = x }, Point) end

level = {
	get_time_hours = function() return 12 end,
	object_by_id = function(id) return nil end,
}

-- The first figure of a vertex is its level.
local graph = {}
function graph:valid_vertex_id(id) return id >= 0 and id < 100 end
function graph:vertex(id) return { level_id = function() return math.floor(id / 10) end } end
function game_graph() return graph end

-- ---- objects
objects = {}
clsid = { smart_terrain = 7, person = 8, player = 9 }
is_squad_monster = { reed_beasts = true }
function IsStalker(object, class) return class == clsid.person end
function alife_object(id) return objects[id] end
function get_story_se_object(name) return name == "miller" and objects[201] or nil end
function get_object_squad(object) return { id = 200 } end
function ai_squad_leader(squad_id) return squad_id == 200 and 201 or 65535 end

local simulator = {}
function simulator:actor() return objects[0] end
function simulator:object(id) return objects[id] end
function simulator:level_name(number) return "level_" .. number end
function simulator:create(section, position, level_vertex, game_vertex)
	step("create", section)
	return make_squad(103, section, "the_pilots", position.x, {})
end
function alife() return simulator end

cse_alife_online_offline_group = {
	update = function(self) step("group.update", self) end,
	can_switch_online = function(self) step("group.can_switch_online", self) return true end,
	can_switch_offline = function(self) step("group.can_switch_offline", self) return true end,
}
cse_alife_smart_zone = { update = function(self) step("zone.update", self) end }

class "property_evaluator"
function property_evaluator:__init() end
class "action_base"
function action_base:__init() end
function action_base:initialize() end
function action_base:execute() end
function action_base:finalize() end

-- ---- settings: name = { [section] = { { key, value }, ... } }
files = { ["system.ltx"] = {
	tanners_novice = {}, pilots_novice = {}, engine_bodies = { { "kept_near", "5" } },
} }
local Ini = {}
Ini.__index = Ini
local function value_of(ini, section, key)
	for _, line in ipairs(ini.rows[section] or {}) do
		if line[1] == key then return line[2] end
	end
end
function Ini:section_exist(section) return self.rows[section] ~= nil end
function Ini:line_exist(section, key) return value_of(self, section, key) ~= nil end
function Ini:line_count(section) return #self.rows[section] end
function Ini:r_line(section, i)
	local line = self.rows[section][i + 1]
	return true, line[1], line[2]
end
function Ini:r_string(section, key) return value_of(self, section, key) end
function Ini:r_string_ex(section, key) return value_of(self, section, key) end
function Ini:r_float(section, key) return tonumber(value_of(self, section, key)) end
function Ini:r_float_ex(section, key) return tonumber(value_of(self, section, key)) end
function Ini:r_u32(section, key) return tonumber(value_of(self, section, key)) end
function Ini:r_bool(section, key) return value_of(self, section, key) == "true" end
function ini_file(name) return files[name] and setmetatable({ rows = files[name] }, Ini) or nil end
function system_ini() return ini_file("system.ltx") end

-- ---- the engine's side of the life
local answers = {
	squads_target = function(id) return life.goals[id] or -1 end,
	squads_stays = function(id) return life.stays[id] == true end,
	squads_garrison = function(id) return life.garrisons and life.garrisons[id] or -1 end,
	squads_is_held = function(id) return life.held[id] == true end,
	squads_is_led_by_life = function(id) return life.goals[id] ~= nil and not life.held[id] end,
	squads_mark = function(terrain, squad) return life.marks[terrain] or -1 end,
	squads_places = function() return #life.places end,
	squads_place = function(i) return life.places[i + 1] end,
	squads_faction = function(id) return life.factions and life.factions[id] or "" end,
	squads_held = function(id, held) life.held[id] = held or nil end,
	squads_chose = function(id, terrain) life.goals[id], life.stays[id] = terrain, nil end,
	squads_arrived = function(id, terrain) life.stays[id] = true end,
	births_admits = function(section) return life.columns[section] or -1 end,
	births_peoples = function() return "the_tanners,the_pilots," end,
	zone_interval = function() return life.interval end,
	zone_spares_community = function(name) return life.spared[name] == true end,
	zone_spares_person = function(id) return life.spared_people[id] == true end,
	word_ready = function() return life.word_ready end,
	word_camps = function() return life.camps end,
	word_wanted = function() return {} end,
	word_mark = function() return true end,
	word_keep = function() return true end,
	goods_rounds = function(id) return -1 end,
	goods_kind = function(section) return section == "bread" and 0 or -1 end,
	goods_kinds = function() return { meals = 0, dressings = 1, rounds = 2, arms = 3, kit = 4, artefacts = 5 } end,
	goods_supply = function(id, kind) return 350 end,
	day_lives = function() return life.lives end,
	day_class = function(scheme) return scheme end,
	day_activity = function(name) return -1 end,
	day_seat = function(terrain, way) return life.seats[way] or -1 end,
	day_holder = function(seat) return -1 end,
	day_wish = function(id) return life.wishes[id] or -1 end,
	day_does = function(id) return life.does[id] or -1 end,
	day_fits = function() return 0 end,
}
-- What the scripts tell the life; what they only ask is no step.
local told = { squads_held = true, squads_chose = true, squads_arrived = true, squads_again = true,
	squads_community = true, zone_look_now = true, word_mark = true, word_keep = true,
	air_happened = true }
life_engine = setmetatable({}, { __index = function(_, name)
	return function(...)
		if told[name] then step("life." .. name, ...) end
		if answers[name] then return answers[name](...) end
	end
end })

-- ---- the world
function make_terrain(id, name, x, vertex)
	local terrain = smart_terrain.se_smart_terrain(id, name, x, vertex)
	objects[id], db.smart_terrain_by_id[id] = terrain, terrain
	SIMBOARD.smarts[id] = { smrt = terrain, squads = {}, population = 0 }
	simulation_objects.get_sim_obj_registry().objects[id] = terrain
	return terrain
end

function make_person(id, squad, x)
	local person = { id = id, tag = "person_" .. id, position = at(x), group_id = squad.id, m_level_vertex_id = 1,
		m_game_vertex_id = squad.m_game_vertex_id, m_smart_terrain_id = 65535 }
	function person:alive() return true end
	function person:clsid() return clsid.person end
	function person:community() return squad.player_id end
	function person:name() return self.tag end
	objects[id] = person
	return person
end

function make_squad(id, name, community, x, people)
	local squad = sim_squad_scripted.sim_squad_scripted(id, name, community, x)
	objects[id], SIMBOARD.squads[id] = squad, squad
	for i, person in ipairs(people) do squad.people[i] = make_person(person, squad, x) end
	SendScriptCallback("squad_on_register", squad)
	return squad
end

-- A mill by a ford, with two squads, and a quarry on another level.
function begin()
	local player = { id = 0, tag = "player", position = at(0), m_game_vertex_id = 10 }
	function player:clsid() return clsid.player end
	function player:community() return "the_rangers" end
	function player:am_i_reached(squad) return false end
	function player:on_reach_target(squad) step("on_reach_target", self, squad, squad.assigned_target_id) end
	objects[0], db.actor = player, player
	SIMBOARD = sim_board.simulation_board()
	ford = make_terrain(11, "ford", 10, 10)
	mill = make_terrain(12, "mill", 500, 11)
	quarry = make_terrain(13, "quarry", 90, 21)
	walkers = make_squad(101, "walkers", "the_tanners", 200, { 201, 202 })
	strays = make_squad(102, "strays", "the_pilots", 250, { 203, 204 })
end

-- The terrain it belongs to, the one it goes to, the one it is at, and whether it goes or stays.
function fields(squad)
	return tostring(squad.smart_id) .. " " .. tostring(squad.assigned_target_id) .. " "
		.. tostring(squad.current_target_id) .. " " .. tostring(squad.current_action)
end
)lua";

constexpr const char* facade_squads = R"lua(
class "sim_squad_scripted"

function sim_squad_scripted:__init(id, name, community, x)
	self.id, self.tag, self.player_id = id, name, community
	self.position, self.m_game_vertex_id = at(x), 10
	self.people, self.idle_time = {}, 300
	self.need_to_reset_location_masks = true
end

function sim_squad_scripted:update()
	step("base update", self)
	SendScriptCallback("squad_on_update", self)
	local orders = self:get_script_target()
	if orders ~= nil then self:specific_update(orders) else self:generic_update() end
end

function sim_squad_scripted:generic_update()
	step("base generic_update", self)
	if self.current_action ~= nil then return end
	local place = SIMBOARD:get_squad_target(self)
	if place == nil then return end
	place:on_reach_target(self)
	self.assigned_target_id, self.current_target_id, self.current_action = place.id, nil, 0
end

-- One step after an order: it sets out, it comes.
function sim_squad_scripted:specific_update(order)
	step("specific_update", self, order)
	local target = alife():object(order)
	self.assigned_target_id = order
	if self.smart_id ~= order and target:clsid() == clsid.smart_terrain then
		SIMBOARD:assign_squad_to_smart(self, order)
	end
	if self.current_action == 0 then
		if target:am_i_reached(self) then
			target:on_after_reach(self)
			self.current_target_id, self.current_action = order, 1
			self.stay_time = game.get_game_time()
		end
	elseif self.current_target_id ~= order then
		target:on_reach_target(self)
		self.assigned_target_id, self.current_target_id, self.current_action = nil, nil, 0
	end
end

function sim_squad_scripted:get_script_target()
	step("get_script_target", self)
	return self.orders
end

function sim_squad_scripted:squad_members()
	local i = 0
	return function()
		i = i + 1
		local person = self.people[i]
		return person and { id = person.id, object = person } or nil
	end
end

function sim_squad_scripted:register_member(id)
	step("register_member", self, id)
	self.people[#self.people + 1] = objects[id]
	objects[id].group_id = self.id
end

function sim_squad_scripted:unregister_member(id)
	step("unregister_member", self, id)
	for i, person in ipairs(self.people) do
		if person.id == id then return table.remove(self.people, i) end
	end
end

function sim_squad_scripted:npc_count() return #self.people end
function sim_squad_scripted:section_name() return "tanners_novice" end
function sim_squad_scripted:get_squad_community() return self.player_id end
function sim_squad_scripted:refresh() step("refresh", self) end
function sim_squad_scripted:hide() step("hide", self) end
function sim_squad_scripted:set_location_types() step("set_location_types", self) end
function sim_squad_scripted:check_invulnerability() step("check_invulnerability", self) end
function sim_squad_scripted:get_current_task() return nil end
function sim_squad_scripted:can_switch_online() step("base can_switch_online", self) return true end
function sim_squad_scripted:can_switch_offline() step("base can_switch_offline", self) return true end
)lua";

constexpr const char* facade_board = R"lua(
class "simulation_board"

function simulation_board:__init()
	self.smarts, self.squads = {}, {}
end

function simulation_board:get_squad_target(squad)
	step("base get_squad_target", squad)
	return knobs.choice and self.smarts[knobs.choice].smrt or nil
end

function simulation_board:assign_squad_to_smart(squad, id)
	if squad.smart_id then self.smarts[squad.smart_id].squads[squad.id] = nil end
	squad.smart_id = id
	if id then self.smarts[id].squads[squad.id] = squad end
end

function simulation_board:setup_squad_and_group(object) step("setup_squad_and_group", object) end
function simulation_board:create_squad(terrain, section) step("create_squad", terrain, section) end

function simulation_board:remove_squad(squad)
	step("remove_squad", squad)
	self.squads[squad.id] = nil
end
)lua";

constexpr const char* facade_terrains = R"lua(
active_factions = { the_tanners = true }
nearest_to_actor_smart = {}

class "se_smart_terrain"

function se_smart_terrain:__init(id, name, x, vertex)
	self.id, self.tag = id, name
	self.position, self.m_game_vertex_id = at(x), vertex
	self.props, self.max_population = { base = 1 }, 2
	self.npc_info, self.npc_by_job_section, self.stalker_jobs = {}, {}, {}
	self.default_faction, self.respawn_idle = "the_tanners", 86400
end

function se_smart_terrain:update() step("base update", self) end
function se_smart_terrain:check_smart_faction() step("base check_smart_faction", self) end
function se_smart_terrain:select_npc_job(info, now, surge) step("base select_npc_job", self, info, now, surge) end

function se_smart_terrain:target_precondition(squad, ignore_population, skip_props)
	step("base target_precondition", self, squad, ignore_population, skip_props)
	return true
end

function se_smart_terrain:switch_to_desired_job(npc)
	step("base switch_to_desired_job", self, npc:id())
	local info = self.npc_info[npc:id()]
	for _, job in ipairs(self.stalker_jobs) do
		if job.section == info.need_job then
			info.job, info.need_job = job, nil
			self.npc_by_job_section[job.section] = npc:id()
		end
	end
end

-- Whether the period has passed is what a birth hangs on in the base function.
function se_smart_terrain:try_respawn()
	local names = {}
	for name, line in pairs(self.respawn_params) do
		names[#names + 1] = name .. "(" .. table.concat(line.squads or {}, " ") .. ")"
	end
	table.sort(names)
	local passed = game.get_game_time():diffSec(self.last_respawn_update)
	step("try_respawn", self, table.concat(names, " "), passed >= self.respawn_idle and "due" or "early")
	if knobs.fault then error(knobs.fault, 0) end
end

function se_smart_terrain:on_reach_target(squad)
	step("on_reach_target", self, squad, squad.assigned_target_id)
	SIMBOARD:assign_squad_to_smart(squad, self.id)
end

function se_smart_terrain:register_npc(object)
	step("register_npc", self, object)
	object.m_smart_terrain_id = self.id
end

function se_smart_terrain:unregister_npc(object)
	step("unregister_npc", self, object)
	object.m_smart_terrain_id = 65535
end

function se_smart_terrain:on_after_reach(squad) step("on_after_reach", self, squad) end
function se_smart_terrain:am_i_reached(squad) return squad.there == self.id end
function se_smart_terrain:evaluate_prior(squad) return simulation_objects.evaluate_prior(self, squad) end
function se_smart_terrain:stayed_squad_count() return knobs.stayed or 0 end
function se_smart_terrain:clsid() return clsid.smart_terrain end
function se_smart_terrain:name() return self.tag end
function se_smart_terrain:show() step("show", self) end
function se_smart_terrain:update_jobs() step("update_jobs", self) end
)lua";

constexpr const char* facade_hazards = R"lua(
class "CSurgeManager"

function CSurgeManager:__init()
	self.tag, self.objects_to_kill = "emission", {}
	self.started, self._state_loaded = false, true
	self.last_surge_time, self._delta = moment(0), 1000
end

function CSurgeManager:get_objects_to_kill() step("base get_objects_to_kill", self) end
function CSurgeManager:delay_kill(id) step("base delay_kill", self, id) end
function CSurgeManager:pos_in_cover(position) return position.x < 100 end
function CSurgeManager:start(manual) step("base start", self, manual) end

function CSurgeManager:new_surge_time(reset)
	step("base new_surge_time", self, reset)
	self._delta = 1000
end

local manager
function get_surge_manager()
	manager = manager or CSurgeManager()
	return manager
end

function can_destroy_squad(squad, spared, sim, graph) return not spared[squad.player_id] end
function check_squad_smart_props(id) return false end
function job_in_surge_cover(object, job) return false end
function is_started() return get_surge_manager().started end
)lua";

constexpr const char* facade_storms = R"lua(
class "CPsiStormManager"

function CPsiStormManager:__init() self.tag = "storm" end
function CPsiStormManager:turn_to_zombie(object, squad) step("base turn_to_zombie", self, object, squad) end
function CPsiStormManager:start(manual) step("base start", self, manual) end

local manager
function get_psi_storm_manager()
	manager = manager or CPsiStormManager()
	return manager
end
)lua";

constexpr const char* facade_news = R"lua(
class "DynamicNewsManager"

function DynamicNewsManager:__init() end

function DynamicNewsManager:monster_on_respawn(npc, near)
	step("base monster_on_respawn", npc, near)
	return "told"
end
function DynamicNewsManager:npc_on_death_callback(victim, who)
	step("base npc_on_death_callback", victim, who)
	return "told"
end
function DynamicNewsManager:monster_on_death_callback(victim, who)
	step("base monster_on_death_callback", victim, who)
	return "told"
end
function DynamicNewsManager:DeathBySurge(victim, who, community)
	step("base DeathBySurge", victim, who, community)
	return "told"
end
function DynamicNewsManager:FoundCorpse(victim, sender)
	step("base FoundCorpse", victim, sender)
	return "told"
end
function DynamicNewsManager:FoundArtefact(sender, item)
	step("base FoundArtefact", sender, item)
	return "told"
end
function DynamicNewsManager:FoundFood(sender, item)
	step("base FoundFood", sender, item)
	return "told"
end
function DynamicNewsManager:FoundMedicine(sender, item)
	step("base FoundMedicine", sender, item)
	return "told"
end
function DynamicNewsManager:BoughtItems(sender, seller, list)
	step("base BoughtItems", sender, seller, list)
	return "told"
end
function DynamicNewsManager:KillWounded(sender, victim, is_hostage)
	step("base KillWounded", sender, victim, is_hostage)
	return "told"
end
function DynamicNewsManager:GossipBounty()
	step("base GossipBounty")
	return "told"
end
function DynamicNewsManager:GossipTaskRepeatTimeout(task)
	step("base GossipTaskRepeatTimeout", task)
	return "told"
end
function DynamicNewsManager:RadioInHeli(sender, enemy)
	step("base RadioInHeli", sender, enemy)
	return "told"
end

local manager
function get_dynamic_news()
	manager = manager or DynamicNewsManager()
	return manager
end
)lua";

constexpr const char* facade_effects = R"lua(
function drx_sl_setup_assault_local(actor, npc, p)
	step("base drx_sl_setup_assault_local", actor, npc, p)
	return "told"
end
function drx_sl_setup_assault_mutant(actor, npc, p)
	step("base drx_sl_setup_assault_mutant", actor, npc, p)
	return "told"
end
function drx_sl_setup_assault_zombied(actor, npc, p)
	step("base drx_sl_setup_assault_zombied", actor, npc, p)
	return "told"
end
function drx_sl_setup_bounty_hunt(actor, npc, p)
	step("base drx_sl_setup_bounty_hunt", actor, npc, p)
	return "told"
end
function on_init_bounty_hunt(actor, npc, p)
	step("base on_init_bounty_hunt", actor, npc, p)
	return "told"
end
)lua";

// A name nobody declared is an error here: the game passes over it without a word.
constexpr const char* facade_callbacks = R"lua(
local intercepts = {
	actor_on_first_update = {}, actor_on_net_destroy = {}, actor_on_update = {}, load_state = {}, save_state = {},
	npc_on_death_callback = {}, npc_on_net_destroy = {}, npc_on_net_spawn = {}, npc_on_update = {}, npc_on_use = {},
	smart_terrain_on_update = {}, squad_on_register = {}, squad_on_unregister = {}, squad_on_update = {},
}
asked_for = 0

function callback_set(name, func)
	assert(type(func) == "function", name)
	intercepts[name][func] = true
	asked_for = asked_for + 1
end

function make_callback(name, ...)
	for func in pairs(intercepts[name]) do func(...) end
end

config = {}
function config:r_value(section, key, kind, default)
	if knobs[key] == nil then return default end
	return knobs[key]
end
)lua";

// Somebody else's script.
constexpr const char* facade_visitor = R"lua(
function listen()
	for _, name in ipairs({ "squad_on_update", "smart_terrain_on_update" }) do
		RegisterScriptCallback(name, function(object) step("heard " .. name, object) end)
	end
end

function wrap_the_goal()
	local class = sim_squad_scripted.sim_squad_scripted
	local before = class.generic_update
	class.generic_update = function(self)
		step("visitor", self)
		return before(self)
	end
end

function break_the_goal()
	sim_squad_scripted.sim_squad_scripted.generic_update = function(self) breaks() end
end

function close_the_mill()
	local class = smart_terrain.se_smart_terrain
	local before = class.target_precondition
	class.target_precondition = function(self, ...) return self.id ~= mill.id and before(self, ...) end
end

function siege() return knobs.siege == true end
function breaks() error("the lamp is out", 0) end
function five() return 5 end
)lua";

const Scripts& invented_scripts()
{
    static const Scripts scripts{
        {"_g", facade_globals},
        {"sim_squad_scripted", facade_squads},
        {"sim_board", facade_board},
        {"smart_terrain", facade_terrains},
        {"surge_manager", facade_hazards},
        {"psi_storm_manager", facade_storms},
        {"dynamic_news_manager", facade_news},
        {"xr_effects", facade_effects},
        {"axr_main", facade_callbacks},
        {"visitor", facade_visitor},
        {"simulation_objects", R"lua(
local registry = { objects = {} }
function registry:update_avaliability(object)
	step("update_avaliability", object)
	local condition = object.sim_avail
	local is_open = not condition or xr_logic.pick_section_from_condlist(nil, object, condition) == "true"
	self.objects[object.id] = is_open and object or nil
end
function get_sim_obj_registry() return registry end

function evaluate_prior(target, squad)
	step("base evaluate_prior", target, squad)
	return 3
end
function is_on_the_same_level(one, other) return true end
function is_on_the_linked_level(one, other) return false end
)lua"},
        {"sim_squad_fighting", R"lua(
function CheckFight(one, other)
	step("base CheckFight", one, other)
	return knobs.fight == true
end
function InitFight(one, other) step("InitFight", one, other) end
)lua"},
        {"axr_trade_manager", R"lua(
function npc_trade_buy_sell(npc) step("base npc_trade_buy_sell", npc) end
)lua"},
        {"trade_manager", R"lua(
function trade_init(npc, ini) step("trade_init", npc, ini) end
)lua"},
        {"db", R"lua(
storage, offline_objects, spawned_vertex_by_id, smart_terrain_by_id, used_level_vertex_ids = {}, {}, {}, {}, {}
OnlineStalkers = {}
)lua"},
        {"xr_logic", R"lua(
-- The first option whose flags are all set.
function pick_section_from_condlist(actor, npc, list)
	for _, option in ipairs(list) do
		if option.torn then error("the list is torn", 0) end
		local holds = true
		for _, check in pairs(option.infop_check or {}) do holds = holds and has_alife_info(check.name) end
		if holds then return option.section end
	end
end
)lua"},
        {"xr_conditions", "function surge_started() return knobs.surge == true end\n"},
        {"xr_wounded", R"lua(
function is_wounded(npc) return false end
function unlock_medkit(npc) end
)lua"},
        {"xr_meet", "function process_npc_usability(npc) end\n"},
        {"xr_statistic", "function smart_terrain_mark_visited(terrain) step(\"mark_visited\", terrain) end\n"},
        {"state_mgr", "no_idle_alife_ids = {}\n"},
        {"modules", "stype_stalker = 0\n"},
        {"dialogs", "function transfer_medkit(first, second) step(\"transfer_medkit\", first, second) end\n"},
        {"gulag_general", R"lua(
job_info_by_job_type_id = {}
function get_job_prior(job) return job.prior end
function get_job_precondition(job) return nil end
)lua"},
        {"game_relations", R"lua(
factions_list = { "the_tanners", "the_pilots" }
function is_factions_enemies(one, other) return knobs.war == true and one ~= other end
function get_factions_community(from, to) return knobs.goodwill or 0 end
function set_factions_community_num(from, to, value) step("set_factions_community_num", from, to, value) end
function change_actor_relation(from, value) step("change_actor_relation", from, value) end
)lua"},
        {"utils", R"lua(
function load_var(object, name, default)
	if knobs[name] == nil then return default end
	return knobs[name]
end
)lua"},
        {"alun_utils", "function save_var(object, name, value) step(\"save_var\", name, value) end\n"},
        {"axr_task_manager", "bounties_by_id = {}\n"},
        {"axr_companions", "companion_squads = {}\n"},
        {"safe_release_manager", "function release(object) step(\"release\", object) end\n"},
        {"bind_campfire", "function turn_off_campfires_by_smart_name(name) step(\"turn_off_campfires\", name) end\n"},
    };
    return scripts;
}

// What the scripts of the life read of configs\engine, as it is shipped; the invented settings go before it.
const std::string& shipped_sections()
{
    static const std::string sections = [] {
        std::string asked, text;
        for (const std::string name : facade_scripts)
            asked += file_text(shipped_data() / "scripts" / (name + ".script"));
        const auto quoted = [](const shared_str& value) {
            return "[==[" + std::string(value ? value.c_str() : "") + "]==]";
        };
        for (const CInifile::Sect* const section : tests::engine_data().sections())
        {
            const std::string name = section->Name.c_str();
            if (!asked.contains("\"" + name + "\""))
                continue;
            const std::string place = "files[\"system.ltx\"]." + name;
            text += place + " = " + place + " or {\n";
            for (const CInifile::Item& line : section->Data)
                text += "\t{ " + quoted(line.first) + ", " + quoted(line.second) + " },\n";
            text += "}\n";
        }
        return text;
    }();
    return sections;
}

// ---- the game's machine ---------------------------------------------------------------------------------------------

void export_nothing(lua_State*) {}

// The next one to need the file system starts it anew.
void close_the_files()
{
    FS._destroy();
    FS.m_Flags.set(CLocatorAPI::flReady, false);
}

// The invented game with the scripts of the life as they are shipped, begun.
class InventedGame
{
public:
    explicit InventedGame(const std::initializer_list<const char*> decisions = {})
    {
        const std::string root = m_folder.string() + "\\", config = (m_folder / "fsgame.ltx").string(),
                          empty = (m_folder / "empty.ltx").string();
        fs::create_directories(m_folder / "gamedata" / "scripts");
        fs::create_directories(m_folder / "gamedata" / "configs");
        for (const auto& [name, text] : invented_scripts())
            write(m_folder / "gamedata" / "scripts" / (name + ".script"),
                name == "_g" ? text + shipped_sections() : text);
        for (const std::string name : facade_scripts)
            write(m_folder / "gamedata" / "scripts" / (name + ".script"),
                file_text(shipped_data() / "scripts" / (name + ".script")));
        write(empty, "\r\n");
        write(config,
            "$app_data_root$ = false| false| " + root + "\r\n" +
                "$game_data$ = false| false| " + root + "| gamedata\\\r\n" +
                "$game_config$ = false| false| $game_data$| configs\\\r\n" +
                "$game_scripts$ = false| false| $game_data$| scripts\\| *.script\r\n" +
                "$logs$ = false| false| $app_data_root$| logs\\\r\n");
        close_the_files();
        FS._initialize(config.c_str());
        m_settings = std::make_unique<CInifile>(empty.c_str(), true, true, false);
        pSettingsGrizzly = m_settings.get();
        GEnv.ScriptEngine = xr_new<CScriptEngine>();
        GEnv.ScriptEngine->init(&export_nothing, true);
        LifeLua::Forget();

        const std::string begun = ask("dead_air_x64_life.on_game_start() begin()");
        CHECK(begun == "nothing", "%s", begun.c_str());
        for (const char* const decision : decisions)
            install(decision);
        (void)ask("taken()");
    }

    ~InventedGame()
    {
        xr_delete(GEnv.ScriptEngine);
        pSettingsGrizzly = nullptr;
        close_the_files();
        std::error_code error;
        fs::remove_all(m_folder, error);
    }

    // What a piece of a script answers.
    std::string ask(const std::string& code) const
    {
        lua_State* const L = GEnv.ScriptEngine->lua();
        const int top = lua_gettop(L);
        std::string text = luaL_dostring(L, code.c_str()) ? "failed: " : "";
        if (lua_gettop(L) == top)
            text += "nothing";
        else if (lua_isboolean(L, -1))
            text += lua_toboolean(L, -1) ? "true" : "false";
        else if (const char* const answer = lua_tostring(L, -1))
            text += answer;
        else
            text += lua_typename(L, lua_type(L, -1));
        lua_settop(L, top);
        return text;
    }

    // As LifeDecisions::Settle does it.
    void install(const std::string& decision) const
    {
        static const Rows rows = rows_of(file_text(shipped_data() / "configs" / "dead_air_x64_life_decisions.ltx"));
        const auto row = rows.find(decision);
        const bool known = row != rows.end() && row->second.contains("install");
        const std::string script = known ? row->second.at("install") : "nobody";
        const std::string answer = ask(script + ".install(\"" + decision + "\")");
        CHECK(!answer.starts_with("failed"), "%s: %s", decision.c_str(), answer.c_str());
    }

private:
    fs::path m_folder = fs::temp_directory_path() / "grizzly_tests_facade";
    std::unique_ptr<CInifile> m_settings;

    static void write(const fs::path& path, const std::string& text) { std::ofstream(path, std::ios::binary) << text; }
};

void answers(const InventedGame& game, const std::string& code, const std::string& wanted,
    const std::source_location where = std::source_location::current())
{
    if (const std::string answer = game.ask(code); answer != wanted)
        tests::fail(where.file_name(), int(where.line()), wanted.c_str(), "it is: %s", answer.c_str());
}

std::vector<std::string> g_facade_log;

// The lines of the engine's log about the life while it lives.
struct FacadeLog
{
    LogCallback before = SetLogCB({[](void*, pcstr line) {
                                       if (strstr(line, "[LIFE]"))
                                           g_facade_log.emplace_back(line);
                                   },
        nullptr});

    FacadeLog() { g_facade_log.clear(); }
    ~FacadeLog() { SetLogCB(before); }
};
} // namespace

// ---- names, over the texts ------------------------------------------------------------------------------------------

TEST(life_facade, the_engine_calls_what_there_is)
{
    std::map<std::string, std::map<std::string, int>> given;
    for (const char* const script : facade_scripts)
        given.emplace(script, functions_of(script_text(script)));
    std::vector<Call> calls;
    for (const auto& [file, source] : engine_sources())
        add_calls(file, source, calls);
    CHECK(calls.size() > 40, "%zu calls", calls.size());
    for (const Call& call : calls)
    {
        const size_t dot = call.function.find('.');
        const std::map<std::string, int>& functions = given[call.function.substr(0, dot)];
        const auto function = functions.find(call.function.substr(dot + 1));
        const int parameters = function == functions.end() ? -1 : function->second;
        CHECK(parameters >= 0, "%s calls %s, and there is none", call.file.c_str(), call.function.c_str());
        CHECK(call.arguments == parameters, "%s calls %s with %d, it takes %d", call.file.c_str(),
            call.function.c_str(), call.arguments, parameters);
    }
}

TEST(life_facade, the_scripts_call_what_the_engine_gives)
{
    std::set<std::string> given;
    for (const auto& [file, source] : engine_sources())
    {
        constexpr std::string_view table = "(luaState, \"life_engine\")", exported = "def(\"";
        const std::string& text = source.text;
        for (size_t at = text.find(table); at != std::string::npos; at = text.find(table, at + 1))
        {
            const size_t end = text.find("];", at);
            for (size_t name = text.find(exported, at); name < end; name = text.find(exported, name + 1))
            {
                const size_t first = name + exported.size();
                given.insert(text.substr(first, text.find('"', first) - first));
            }
        }
    }

    size_t asked = 0;
    for (const auto& entry : fs::directory_iterator(shipped_data() / "scripts"))
    {
        const std::string source = file_text(entry.path()), file = entry.path().filename().string();
        if (entry.path().extension() != ".script" || !source.contains("life_engine"))
            continue;
        const Text script = without_comments(source, true);
        std::set<std::string> tables{"life_engine"};
        for (const size_t use : uses_of(script, "life_engine")) // local engine = life_engine
        {
            if (sign_before(script.text, use) == '=' && !script.text.substr(use).starts_with("life_engine."))
                tables.insert(word_before(script.text, script.text.rfind('=', use)).text);
        }
        for (const auto& [table, name] : references_of(script))
        {
            if (!tables.contains(table))
                continue;
            ++asked;
            CHECK(given.contains(name), "%s asks for %s.%s", file.c_str(), table.c_str(), name.c_str());
        }
    }
    CHECK(given.size() > 60 && asked > 60, "%zu given, %zu asked for", given.size(), asked);
}

// Conversations, pages of options and other scripts name functions of the life by hand.
TEST(life_facade, what_the_data_names_is_there)
{
    std::map<std::string, std::set<std::string>> given;
    for (const char* const script : facade_scripts)
        given.emplace(script, names_of(script_text(script)));
    const std::set<std::string> kinds{".script", ".xml", ".xmlp", ".ltx"};
    constexpr std::string_view family = "dead_air_x64_life";
    size_t named = 0;
    for (const auto& entry : fs::recursive_directory_iterator(shipped_data()))
    {
        const std::string kind = entry.path().extension().string();
        std::string text = kinds.contains(kind) ? file_text(entry.path()) : std::string();
        if (!text.contains(family))
            continue;
        if (kind == ".script")
            text = without_comments(text, true).text;
        for (size_t at = text.find(family); at != std::string::npos; at = text.find(family, at + 1))
        {
            size_t dot = at;
            while (dot < text.size() && in_name(text[dot]))
                ++dot;
            const auto script = given.find(text.substr(at, dot - at));
            const bool alone = !at || (!in_name(text[at - 1]) && !strchr(".\\/", text[at - 1]));
            if (!alone || script == given.end() || dot == text.size() || text[dot] != '.')
                continue;
            size_t first = dot + 1;
            const std::vector<std::string> name = names_at(text, first);
            if (name.empty() || kinds.contains("." + name.front()))
                continue;
            ++named;
            CHECK(script->second.contains(name.front()), "%s names %s.%s", entry.path().filename().string().c_str(),
                script->first.c_str(), name.front().c_str());
        }
    }
    CHECK(named > 40, "%zu names", named);
}

TEST(life_facade, a_facade_stands_for_what_its_row_names)
{
    const Rows rows = rows_of(file_text(shipped_data() / "configs" / "dead_air_x64_life_decisions.ltx"));
    std::set<std::string> decisions;
    for (const auto& [decision, row] : rows)
    {
        const auto script = row.find("install");
        if (script == row.end())
            continue;
        decisions.insert(decision);
        const std::map<std::string, int> functions = functions_of(script_text(script->second));
        const auto install = functions.find("install");
        CHECK(install != functions.end() && install->second == 1, "%s", decision.c_str());
        CHECK(rows.at("life").contains(script->second), "%s is no script of the life", script->second.c_str());
    }
    CHECK(decisions.size() > 10, "%zu decisions", decisions.size());

    for (const Replaced& row : replaced_functions)
    {
        const std::string name = full_name(row, ":");
        const auto decision = rows.find(row.decision);
        CHECK(decision != rows.end(), "%s", row.decision);
        if (decision == rows.end() || row.asks)
            continue;
        const std::string functions = decision->second.at("functions") + ",";
        CHECK(functions.contains(name + ","), "[%s] does not name %s", row.decision, name.c_str());
    }

    // The invented base scripts are of the interface the facades expect.
    compare_with_base([](const std::string& script) -> std::optional<Text> {
        const auto text = invented_scripts().find(script);
        if (text == invented_scripts().end())
            return std::nullopt;
        return without_comments(text->second, true);
    });
}

// ---- the facades ----------------------------------------------------------------------------------------------------

TEST(life_facade, every_script_starts)
{
    const InventedGame game;
    for (const std::string script : facade_scripts)
    {
        answers(game, "return type(" + script + ")", "table");
        answers(game, "if " + script + ".on_game_start then " + script + ".on_game_start() end", "nothing");
    }
    answers(game, "return axr_main.asked_for > 10", "true");
    // The game starts a script with a scheme once more.
    answers(game, "local n = axr_main.asked_for dead_air_x64_life_acts.on_game_start() return axr_main.asked_for == n",
        "true");
    // What they keep in a save is their own, and gone from it when it was read.
    answers(game, R"lua(
        local kept = { other = 5 }
        SendScriptCallback("save_state", kept)
        local own = type(kept.dead_air_x64_life_word)
        SendScriptCallback("load_state", kept)
        return own .. " " .. tostring(kept.dead_air_x64_life_word) .. " " .. kept.other)lua", "table nil 5");
    // The numbers of people and needs are of one life: in another one they name nobody that was meant.
    answers(game, R"lua(
        task_manager = { get_task_manager = function() return { task_info = {} } end }
        life_engine.word_now = function() return 50 end
        local function after(number)
            life_engine.word_life = function() return number end
            dead_air_x64_life_word.turn()
            local kept = {}
            SendScriptCallback("save_state", kept)
            local own = kept.dead_air_x64_life_word
            return own.life .. " " .. tostring(own.met[7] ~= nil) .. " " .. tostring(own.gone[3] ~= nil)
        end
        SendScriptCallback("load_state",
            { dead_air_x64_life_word = { met = { [7] = {} }, gone = { [3] = { giver = 7, at = 40 } } } })
        return after(5) .. ", " .. after(5) .. ", " .. after(6))lua", "5 true true, 5 true true, 6 false false");
    answers(game, R"lua(
        taken()
        trade_manager.trade_init({ tag = "seller", id = function() return 7 end }, "a file")
        return taken())lua", "trade_init seller a file");
    answers(game, "return said()", "");
}

TEST(life_facade, names_and_arguments_stay)
{
    const InventedGame game;
    std::string keep = "kept = {}", differ = "local other = {}";
    std::set<std::string> replaced;
    for (const Replaced& row : replaced_functions)
        replaced.insert(full_name(row, "."));
    for (const auto& [script, text] : invented_scripts())
    {
        if (script == "_g" || script == "visitor")
            continue;
        for (const auto& [function, parameters] : functions_of(without_comments(text, true)))
        {
            // of tables that are no classes the names go as they do
            std::string name = script + "." + function;
            std::ranges::replace(name, ':', '.');
            if (name.contains("__init") || name.contains(".registry.") || name.contains(".config."))
                continue;
            keep += " kept['" + name + "'] = " + name;
            differ += " if kept['" + name + "'] ~= " + name + " then other[#other + 1] = '" + name + "' end";
        }
    }
    answers(game, keep, "nothing");
    std::set<std::string> decisions;
    for (const Replaced& row : replaced_functions)
        decisions.insert(row.decision);
    decisions.insert("road");
    for (const std::string& decision : decisions)
        game.install(decision);

    const std::string changed = game.ask(differ + " return ' ' .. table.concat(other, ' ') .. ' '");
    for (const std::string& name : replaced)
        CHECK(changed.contains(" " + name + " "), "%s is that of the base", name.c_str());
    CHECK(size_t(std::ranges::count(changed, ' ')) == replaced.size() + 1, "more than was to be: %s", changed.c_str());
    for (const Replaced& row : replaced_functions)
    {
        const std::string code = "local info = debug.getinfo(" + full_name(row, ".") + ", 'u') "
            "return info.isvararg or info.nparams >= " + std::to_string(row.parameters + (*row.owner ? 1 : 0));
        CHECK(game.ask(code) == "true", "%s", full_name(row, ":").c_str());
    }

    // Whoever the life does not lead or know is a matter of the base function, which gets everything it was given; and
    // a second install changes nothing.
    const char* const twice[]{"squad_turn", "squad_goal", "may_go", "how_good", "online_border", "far_fight",
        "place_turn", "place_owner", "job", "emission", "sale_of_people"};
    for (const char* const decision : twice)
        game.install(decision);
    answers(game, "taken()", "nothing");
    answers(game, "local fight = sim_squad_fighting.CheckFight(walkers, strays) return taken() .. tostring(fight)",
        "base CheckFight walkers straysfalse");
    answers(game, "local prior = simulation_objects.evaluate_prior(mill, walkers) return taken() .. ' ' .. prior",
        "base evaluate_prior mill walkers 3");
    answers(game, "local may = mill:target_precondition(walkers, true, 'third') return taken() .. ' ' .. tostring(may)",
        "base target_precondition mill walkers true third true");
    answers(game, "knobs.choice = 12 local place = SIMBOARD:get_squad_target(walkers) "
        "return taken() .. ' ' .. place.tag",
        "base get_squad_target walkers mill");
    answers(game, "local may = walkers:can_switch_online() return taken() .. ' ' .. tostring(may)",
        "group.can_switch_online walkers true");
    answers(game, "local may = walkers:can_switch_offline() return taken() .. ' ' .. tostring(may)",
        "group.can_switch_offline walkers true");
    answers(game, "surge_manager.get_surge_manager():delay_kill(201) return taken()", "base delay_kill emission 201");
    answers(game, "psi_storm_manager.get_psi_storm_manager():turn_to_zombie(objects[203], strays) return taken()",
        "base turn_to_zombie storm person_203 strays");
    answers(game, R"lua(
        local npc = { tag = "seller", id = function() return 7 end }
        axr_trade_manager.npc_trade_buy_sell(npc)
        db.storage[7] = { object = npc }
        axr_trade_manager.npc_trade_buy_sell(npc)
        return taken())lua", "base npc_trade_buy_sell seller");
    for (const Replaced& row : replaced_functions)
    {
        constexpr size_t given[]{0, 4, 8, 14};
        const bool news = !strcmp(row.decision, "news");
        if (!news && strcmp(row.decision, "task_target") != 0)
            continue;
        const std::string object = news ? "dynamic_news_manager.get_dynamic_news(), " : "";
        answers(game, "local answer = " + full_name(row, ".") + "(" + object + "'one', 'two', 'three') "
            "return taken() .. ' ' .. answer",
            std::string("base ") + row.function + std::string(" one two three").substr(0, given[row.parameters]) +
                " told");
    }
    answers(game, "return said()", "");
}

constexpr const char* turn_begins = "group.update walkers; refresh walkers; heard squad_on_update walkers; "
                                    "check_invulnerability walkers; get_script_target walkers";
constexpr const char* both_in_groups = "; setup_squad_and_group person_201; setup_squad_and_group person_202";

TEST(life_facade, a_turn_goes_in_the_order_of_the_base)
{
    const InventedGame game{"squad_turn", "squad_goal"};
    answers(game, "visitor.listen() life.goals[101] = 11 walkers:update() return taken()",
        std::string("group.update walkers; refresh walkers; set_location_types walkers; heard squad_on_update walkers; "
                    "check_invulnerability walkers; get_script_target walkers; on_reach_target ford walkers nil") +
            both_in_groups);
    answers(game, "return fields(walkers)", "11 11 nil 0");
    answers(game, "return walkers.first_update and walkers.dist_to_actor == 200 "
        "and not walkers.need_to_reset_location_masks",
        "true");
    answers(game, "walkers:update() return taken()", "group.update walkers; refresh walkers");

    // An object that has come says so once in a while, until the life answers.
    const std::string arrival = std::string(turn_begins) + "; life.squads_arrived 101 11";
    answers(game, "walkers.online, walkers.there = true, 11 "
        "clock.ms = clock.ms + 60000 walkers:update() return taken()",
        arrival);
    answers(game, "clock.ms = clock.ms + 2000 walkers:update() return taken()", turn_begins);
    answers(game, "clock.ms = clock.ms + 60000 walkers:update() return taken()", arrival);

    // One that is switched off stays as it is: to the life a script leads it.
    answers(game, "strays.disabled = true strays:update() return taken()",
        "group.update strays; refresh strays; life.squads_held 102 true 102");
    // A squad that lost its last man in a callback has no more of a turn.
    answers(game, R"lua(
        RegisterScriptCallback("squad_on_update", function(squad) squad.people = {} end)
        clock.ms = clock.ms + 60000
        walkers:update()
        return taken())lua",
        "group.update walkers; refresh walkers; heard squad_on_update walkers; check_invulnerability walkers");
    answers(game, "return said()", "");
}

TEST(life_facade, what_the_life_wants_is_carried_out)
{
    const InventedGame game{"squad_turn", "squad_goal"};
    const std::string asked = "get_script_target walkers";
    answers(game, "life.goals[101] = 11 return dead_air_x64_life.go(101, 11)", "0");
    answers(game, "return taken()", asked + "; on_reach_target ford walkers nil" + both_in_groups);
    answers(game, "return fields(walkers)", "11 11 nil 0");
    answers(game, "return dead_air_x64_life.go(101, 11) .. ' ' .. taken()", "0 " + asked);

    answers(game, "clock.s = 500 return dead_air_x64_life.arrive(101, 11, 900, false) .. ' ' .. taken()",
        "0 " + asked + "; on_after_reach ford walkers");
    answers(game, "return fields(walkers) .. ' ' .. walkers.idle_time .. ' ' .. walkers.stay_time.s",
        "11 11 11 1 900 500");
    answers(game, "return dead_air_x64_life.go(101, 12) .. ' ' .. taken()",
        "0 " + asked + "; on_reach_target mill walkers 11" + both_in_groups);
    answers(game, "return fields(walkers)", "12 12 nil 0");

    // A place the game has closed, one that is none, and a squad that is no more.
    answers(game, "simulation_objects.get_sim_obj_registry().objects[13] = nil "
        "return dead_air_x64_life.go(101, 13)", "1");
    answers(game, "return dead_air_x64_life.arrive(101, 999, 0, false)", "1");
    answers(game, "return dead_air_x64_life.go(999, 11) .. dead_air_x64_life.arrive(999, 11, 0, false)", "22");
    answers(game, "taken() return fields(walkers)", "12 12 nil 0");

    // An order somebody has written meanwhile stands, and the life hears of it.
    answers(game, R"lua(
        walkers.smart_id, walkers.assigned_target_id = 13, 13
        return dead_air_x64_life.go(101, 11) .. " " .. taken())lua", "0 " + asked + "; life.squads_chose 101 13");
    answers(game, "return fields(walkers)", "13 13 nil 0");

    // Somebody's own fights of squads that are no objects.
    answers(game, R"lua(
        life.goals[102] = 11
        dead_air_x64_life.go(102, 11)
        dead_air_x64_life.go(101, 11)
        knobs.enable_offline_battles, knobs.fight = true, true
        taken()
        return dead_air_x64_life.arrive(101, 11, 0, true) .. " " .. taken())lua",
        "0 " + asked + "; on_after_reach ford walkers; base CheckFight walkers strays; InitFight walkers strays");
    answers(game, "dead_air_x64_life.leave(101) return taken()", "remove_squad walkers");
    answers(game, "return said()", "");
}

TEST(life_facade, a_script_leads_and_lets_go)
{
    const InventedGame game{"squad_turn", "squad_goal"};
    answers(game, R"lua(
        visitor.listen()
        life.goals[101] = 12
        dead_air_x64_life.go(101, 12)
        dead_air_x64_life.arrive(101, 12, 900, false)
        taken()
        return fields(walkers) .. " " .. walkers.idle_time)lua", "12 12 12 1 900");

    // The old mechanism moves it step by step, and it stays as long as its section says.
    const std::string next_turn = "clock.ms = clock.ms + 60000 walkers:update() return taken()";
    answers(game, "walkers.orders = 13 " + next_turn,
        std::string(turn_begins) +
            "; life.squads_held 101 true 13; specific_update walkers 13; on_reach_target quarry walkers 13");
    answers(game, "return walkers.idle_time", "300");
    answers(game, "walkers.there = 13 " + next_turn,
        std::string(turn_begins) +
            "; specific_update walkers 13; on_after_reach quarry walkers; life.squads_arrived 101 13");
    answers(game, "return fields(walkers)", "13 13 13 1");
    answers(game, "return dead_air_x64_life.go(101, 11) .. ' ' .. fields(walkers)", "0 13 13 13 1");

    answers(game, "taken() walkers.orders = nil " + next_turn,
        std::string(turn_begins) + "; life.squads_held 101 false 65535");
    answers(game, "return dead_air_x64_life.go(101, 11) .. ' ' .. taken()",
        std::string("0 get_script_target walkers; on_reach_target ford walkers 13") + both_in_groups);
    answers(game, "return said()", "");
}

// The terrain its section names is where a garrison lives; what a script writes beside it is an order all the same.
TEST(life_facade, the_home_of_a_garrison_is_no_order)
{
    const InventedGame game{"squad_turn", "squad_goal"};
    answers(game, R"lua(
        life.garrisons = { [101] = 12 }
        life.goals[101], life.goals[102] = 12, 12
        walkers.orders, strays.orders = 12, 12
        walkers:update() strays:update()
        return tostring(life.held[101]) .. tostring(life.held[102]))lua", "niltrue");
    answers(game, R"lua(
        walkers.scripted_target, walkers.orders = "quarry", 13
        clock.ms = clock.ms + 60000
        walkers:update()
        return tostring(life.held[101]))lua", "true");
    answers(game, "return said()", "");
}

TEST(life_facade, whoever_is_wrapped_round_a_facade_is_asked)
{
    const InventedGame game{"squad_goal", "may_go", "how_good"};
    answers(game, "visitor.listen() visitor.wrap_the_goal() life.goals[102] = 11 strays:update() return taken()",
        "base update strays; heard squad_on_update strays; get_script_target strays; visitor strays; "
        "get_script_target strays; on_reach_target ford strays nil; setup_squad_and_group person_203; "
        "setup_squad_and_group person_204");
    answers(game, "return SIMBOARD:get_squad_target(strays).tag .. taken()", "ford");

    // When a goal is due he chooses it himself, by the functions of the base that lie below; asked twice, once.
    answers(game, R"lua(
        knobs.choice = 12
        dead_air_x64_life.ask(102, true)
        dead_air_x64_life.ask(102, true)
        return tostring(dead_air_x64_life.think()) .. " " .. taken())lua",
        "true visitor strays; base generic_update strays; base get_squad_target strays; "
        "on_reach_target mill strays 11; life.squads_chose 102 12");
    answers(game, "return tostring(dead_air_x64_life.think()) .. ' ' .. fields(strays)", "false 12 12 nil 0");

    // Among the places the life admits the best is taken, unless somebody refuses it.
    const std::string choose = R"lua(
        dead_air_x64_life.ask(102, false)
        local calls = 0
        while calls < 100 and dead_air_x64_life.think() do calls = calls + 1 end
        return taken())lua";
    answers(game, "life.places, life.marks = { 11, 12, 13 }, { [11] = 3, [12] = 7, [13] = 0 } " + choose,
        "life.squads_chose 102 12");
    answers(game, "visitor.close_the_mill() " + choose, "life.squads_chose 102 11");
    answers(game, "return said()", "");
}

TEST(life_facade, a_function_that_fails_costs_a_line_and_no_turn)
{
    const InventedGame game{"squad_turn", "squad_goal"};
    answers(game, R"lua(
        visitor.break_the_goal()
        life.goals[101], life.goals[102] = 11, 12
        dead_air_x64_life.ask(101, true)
        dead_air_x64_life.ask(102, true)
        local first, second, third = dead_air_x64_life.think(), dead_air_x64_life.think(), dead_air_x64_life.think()
        return tostring(first) .. tostring(second) .. tostring(third))lua", "truetruefalse");
    answers(game, "return said()", "! [LIFE] the goal of a squad: the lamp is out");
    answers(game, "taken() walkers:update() strays:update() return fields(walkers) .. ', ' .. fields(strays)",
        "11 11 nil 0, 12 12 nil 0");

    // Every squad is looked at in its turn.
    answers(game, R"lua(
        local look = dead_air_x64_life.look_at_next
        local first, second, third = look(false), look(false), look(false)
        return first ~= second and first == third and first + second)lua", "203");
    answers(game, "SIMBOARD.squads = {} return dead_air_x64_life.look_at_next(false)", "-1");
    answers(game, "return said()", "");

    // The same for what the engine calls.
    lua_State* const L = GEnv.ScriptEngine->lua();
    const int top = lua_gettop(L);
    const FacadeLog log;
    for (int again = 0; again < 3; ++again)
    {
        CHECK(!LifeLua::Do("visitor.breaks", 5u, true, "a word"));
        CHECK(LifeLua::Truth("visitor.breaks", true) && !LifeLua::Truth("visitor.breaks", false));
        CHECK(LifeLua::Number("visitor.nothing_like_it", -1.) == -1.);
        CHECK(LifeLua::Number("nobody.at_all", 7.) == 7.);
        CHECK(LifeLua::Number("visitor.five", 0.) == 5.);
        CHECK(LifeLua::Number("visitor.siege", 3.) == 3., "a truth is no number");
    }
    CHECK(lua_gettop(L) == top);
    CHECK(g_facade_log.size() == 3, "%zu lines", g_facade_log.size());
    CHECK(!g_facade_log.empty() && g_facade_log.front().contains("visitor.breaks: the lamp is out"), "%s",
        g_facade_log.empty() ? "" : g_facade_log.front().c_str());
    LifeLua::Forget();
    CHECK(!LifeLua::Do("visitor.breaks"));
    CHECK(g_facade_log.size() == 4, "another game says it anew");
}

TEST(life_facade, people_go_over_in_the_order_of_the_base)
{
    const InventedGame game{"squad_turn", "squad_goal"};
    answers(game, R"lua(
        SIMBOARD:assign_squad_to_smart(walkers, 11)
        SIMBOARD:assign_squad_to_smart(strays, 12)
        objects[203].m_smart_terrain_id, objects[204].m_smart_terrain_id = 12, 12
        return dead_air_x64_life.merge(102, 101) .. " " .. taken())lua",
        "0 unregister_npc mill person_203; unregister_member strays 203; register_member walkers 203; "
        "register_npc ford person_203; setup_squad_and_group person_203; "
        "unregister_npc mill person_204; unregister_member strays 204; register_member walkers 204; "
        "register_npc ford person_204; setup_squad_and_group person_204; hide strays; release strays");
    answers(game, "return tostring(SIMBOARD.squads[102]) .. ' ' .. walkers:npc_count()", "nil 4");
    answers(game, "return dead_air_x64_life.merge(102, 101) .. taken()", "2");

    answers(game, "return dead_air_x64_life.move(202, 65535, 'pilots_novice') .. ' ' .. taken()",
        "0 create pilots_novice; unregister_member walkers 202; register_member pilots_novice 202; "
        "setup_squad_and_group person_202");
    answers(game, "return SIMBOARD.squads[103].smart_id .. ' ' .. objects[202].group_id", "11 103");
    answers(game, "return dead_air_x64_life.move(201, 65535, 'nobody_knows') .. taken()", "2");
    answers(game, "return dead_air_x64_life.move(202, 101) .. ' ' .. taken()",
        "0 unregister_member pilots_novice 202; register_member walkers 202; setup_squad_and_group person_202; "
        "hide pilots_novice; release pilots_novice");

    answers(game, "dead_air_x64_life.leave_alone(204) return taken()",
        "unregister_npc ford person_204; unregister_member walkers 204; release person_204");
    answers(game, "walkers.people = { objects[201] } dead_air_x64_life.leave_alone(201) return taken()",
        "remove_squad walkers");
    answers(game, "return said()", "");
}

TEST(life_facade, a_squad_is_of_the_faction_its_people_joined)
{
    const InventedGame game{"squad_turn", "squad_goal"};
    answers(game, R"lua(
        squad_community_by_behaviour = { the_tanners = "the_tanners", the_pilots = "the_pilots" }
        local look = dead_air_x64_life.look_at_next
        local function after(faction)
            life.factions = { [101] = faction }
            look(false) look(false)
            return walkers.player_id .. " "
        end
        return after(nil) .. after("the_pilots") .. after("nobody_knows_them") .. after(nil))lua",
        "the_tanners the_pilots the_pilots the_tanners ");
    answers(game, "return tostring(taken():find('squads_community'))", "nil");
}

TEST(life_facade, a_mode_hunts_the_player)
{
    const InventedGame game{"squad_turn", "squad_goal", "online_border"};
    answers(game, R"lua(
        files["dead_air_x64_life_modes.ltx"] = {
            life_modes = { { "visitor.breaks", "of_a_siege" }, { "visitor.siege", "of_a_siege" },
                { "one", "nowhere" } },
            of_a_siege = { { "hunts_player_within", "300" }, { "hunters", "the_pilots, the_rangers" },
                { "always_online", "true" } },
        }
        life.goals[101], life.goals[102] = 11, 11
        return tostring(strays:can_switch_offline()) .. " " .. taken())lua", "true group.can_switch_offline strays");
    answers(game, "return said()",
        "! [LIFE] dead_air_x64_life_modes.ltx, [life_modes]: there is no section [nowhere] for one; "
        "! [LIFE] the mode visitor.breaks: the lamp is out");

    answers(game, "knobs.siege = true clock.ms = clock.ms + 2000 "
        "return tostring(strays:can_switch_offline()) .. taken()",
        "false");
    answers(game, "strays:update() return taken()",
        "group.update strays; refresh strays; set_location_types strays; check_invulnerability strays; "
        "get_script_target strays; life.squads_held 102 true 0; specific_update strays 0; "
        "on_reach_target player strays 0");
    answers(game, "walkers:update() return tostring(life.held[101])", "nil");
    answers(game, R"lua(
        taken()
        knobs.siege = false
        clock.ms = clock.ms + 60000
        strays:update()
        return tostring(life.held[102]))lua", "nil");
    answers(game, "axr_companions.companion_squads[102] = strays return strays:can_switch_offline()", "false");
    answers(game, "return said()", "");
}

TEST(life_facade, the_life_says_which_places_are_good)
{
    const InventedGame game{"may_go", "how_good", "far_fight"};
    answers(game, "life.marks[12] = 7 return simulation_objects.evaluate_prior(mill, walkers)", "12");
    answers(game, "return mill:target_precondition(walkers)", "true");
    answers(game, "knobs.stayed = 2 return mill:target_precondition(walkers)", "false");
    answers(game, "return mill:target_precondition(walkers, true)", "true");
    answers(game, "knobs.stayed, knobs.surge = 0, true return mill:target_precondition(walkers)", "false");
    answers(game, "life.spared.the_tanners = true return mill:target_precondition(walkers)", "true");
    answers(game, "mill.props.surge = 1 return mill:target_precondition(strays)", "true");
    answers(game, "SIMBOARD.smarts[12].population = 3 return simulation_objects.evaluate_prior(mill, walkers)", "-1");
    answers(game, R"lua(
        life.marks[12], SIMBOARD.smarts[12].population = 0, 0
        return simulation_objects.evaluate_prior(mill, walkers) .. tostring(mill:target_precondition(walkers)))lua",
        "-1false");
    answers(game, "return taken()", "");

    // Two whom the life leads fight in its rounds, not in those of the base.
    answers(game, R"lua(
        knobs.fight = true
        life.goals[101], life.goals[102] = 11, 11
        local both = sim_squad_fighting.CheckFight(walkers, strays)
        life.held[102] = true
        return tostring(both) .. tostring(sim_squad_fighting.CheckFight(walkers, strays)) .. " " .. taken())lua",
        "falsetrue base CheckFight walkers strays");
}

TEST(life_facade, a_terrain_has_its_turn)
{
    const InventedGame game{"place_turn", "place_owner"};
    answers(game, R"lua(
        visitor.listen()
        mill.respawn_params = { deep = { squads = { "tanners_novice", "pilots_novice" }, num = {} } }
        mill:update()
        return taken())lua",
        "zone.update mill; heard smart_terrain_on_update mill; update_avaliability mill; update_jobs mill; "
        "try_respawn mill deep(tanners_novice pilots_novice) early; show mill");
    answers(game, "ford.online = true ford:update() return taken()",
        "zone.update ford; heard smart_terrain_on_update ford; update_avaliability ford; update_jobs ford; "
        "mark_visited ford; turn_off_campfires ford; show ford");
    answers(game, "return smart_terrain.nearest_to_actor_smart.id .. ' ' .. ford.dist_to_actor", "11 10");
    answers(game, "ford:update() return taken()", "zone.update ford");
    answers(game, "ford.npc_info[201] = { stype = 0, se_obj = objects[201] } clock.ms = clock.ms + 60000 "
        "clock.s = clock.s + 20000 ford:update() return taken()",
        "zone.update ford; heard smart_terrain_on_update ford; update_avaliability ford; update_jobs ford; show ford");
    answers(game, "ford.disabled = true ford:update() ford.disabled = false return taken()",
        "zone.update ford; show ford");

    // Whose it is the life says, and enemies at one place are a war. Every people the rules know may own one.
    answers(game, "return smart_terrain.active_factions.the_pilots", "true");
    answers(game, R"lua(
        dead_air_x64_life_births.own(11, "the_pilots")
        SIMBOARD:assign_squad_to_smart(strays, 11)
        strays.current_target_id, knobs.war = 11, true
        ford:check_smart_faction()
        local war = ford.faction_war_in_progress
        knobs.war = false
        ford:check_smart_faction()
        return tostring(war) .. tostring(ford.faction_war_in_progress) .. " " .. ford.faction)lua",
        "truefalse the_pilots");
    answers(game, "return taken()", "");
    answers(game, "return dead_air_x64_life_births.owner(11)", "the_pilots");

    // The callback of a place that rests comes from the round of the life.
    answers(game, "return dead_air_x64_life_births.visit(11, true) .. ' ' .. taken()",
        "the_pilots heard smart_terrain_on_update ford");
    answers(game, "return dead_air_x64_life_births.visit(11, false) .. taken()", "the_pilots");
    answers(game, "return dead_air_x64_life_births.visit(999, true)", "nil");
    answers(game, "return said()", "");
}

TEST(life_facade, births_ask_the_lines_of_the_terrain)
{
    const InventedGame game;
    answers(game, R"lua(
        life.columns = { tanners_novice = 0, pilots_novice = 1, reed_beasts = 2 }
        local function of(count) return { { section = tostring(count) } } end
        all_lines = {
            deep = { squads = { "tanners_novice", "pilots_novice" }, num = of(4) },
            reeds = { squads = { "reed_beasts" }, num = of(1) },
            carts = { squads = { "handcart" }, num = of(1) },
        }
        mill.respawn_params = all_lines
        local lines = dead_air_x64_life_births.lines(12)
        return lines[0] .. " " .. lines[1] .. " " .. lines[2] .. " " .. tostring(lines[3]) .. " " .. mill.faction)lua",
        "2 2 1 nil the_tanners");

    // The function that stands in the class gets the lines of the one kind, and its period has just passed.
    const std::string bear = "dead_air_x64_life_births.bear(12, 1) "
                             "return taken() .. ' ' .. tostring(mill.respawn_params == all_lines)";
    answers(game, bear, "try_respawn mill deep(pilots_novice) due true");
    answers(game, "dead_air_x64_life_births.bear(12, 3) dead_air_x64_life_births.bear(999, 1) return taken()", "");
    answers(game, "dead_air_x64_life_births.bear_uncounted(12) return taken()", "try_respawn mill carts(handcart) due");
    answers(game, "dead_air_x64_life_births.create(12, 'tanners_novice') return taken()",
        "create_squad mill tanners_novice");
    answers(game, "return said()", "");

    // One that fails is said once and leaves the terrain as it was; an empty list of a mode is no fault.
    for (int again = 0; again < 2; ++again)
        answers(game, "knobs.fault = 'the list is torn' " + bear, "try_respawn mill deep(pilots_novice) due true");
    answers(game, "return said()", "! [LIFE] try_respawn: the list is torn");
    answers(game, "knobs.fault = 'bad argument #1 to \"random\" (interval is empty)' " + bear,
        "try_respawn mill deep(pilots_novice) due true");
    answers(game, "return said()", "");
    answers(game, "all_lines.deep.num = { { torn = true } } local lines = dead_air_x64_life_births.lines(12) "
        "dead_air_x64_life_births.lines(12) return tostring(lines[0]) .. ' ' .. lines[2]", "nil 1");
    answers(game, "return said()", "! [LIFE] mill [deep]: the list is torn");

    // A flag of a story that a terrain hangs on.
    answers(game, R"lua(
        all_lines.deep.num = {}
        mill.sim_avail = { { section = "true", infop_check = { { name = "the_bridge_stands" } } } }
        local births = dead_air_x64_life_births
        local before, unchanged = births.is_open(12), births.with_changed_flag()
        knobs.the_bridge_stands = true
        local changed, again = births.with_changed_flag(), births.with_changed_flag()
        return tostring(before) .. " " .. tostring(unchanged) .. " " .. tostring(changed) .. " " .. tostring(again)
            .. " " .. tostring(births.is_open(12)))lua", "false nil 12 nil true");

    answers(game, R"lua(
        taken()
        relation_registry = { community_relation = function() return 0 end }
        dead_air_x64_life_births.relate("the_tanners", "the_pilots", -500)
        dead_air_x64_life_births.relate("the_tanners", "the_rangers", 400)
        dead_air_x64_life_births.relate("the_tanners", "the_pilots", 0)
        return taken())lua",
        "set_factions_community_num the_tanners the_pilots -500; set_factions_community_num the_tanners the_rangers 400");
}

TEST(life_facade, the_emission_is_that_of_the_game)
{
    const InventedGame game{"emission"};
    answers(game, R"lua(
        life.spared.the_tanners, life.spared_people[204] = true, true
        db.OnlineStalkers = { 201, 202, 203, 204 }
        emission = surge_manager.get_surge_manager()
        emission:get_objects_to_kill()
        return table.concat(emission.objects_to_kill, " ") .. taken())lua", "203");
    answers(game, "emission.objects_to_kill = {} knobs.surge_immuned = true emission:get_objects_to_kill() "
        "return #emission.objects_to_kill", "0");
    answers(game, "emission:delay_kill(203) emission:delay_kill(204) return taken()", "base delay_kill emission 203");
    answers(game, "life.interval = 0.5 emission:new_surge_time(true) return emission._delta .. ' ' .. taken()",
        "500 base new_surge_time emission true");
    answers(game, "emission:start(true) return taken()", "base start emission true; life.zone_look_now");
    answers(game, R"lua(
        local storm = psi_storm_manager.get_psi_storm_manager()
        storm:start(false)
        storm:turn_to_zombie(objects[203], strays)
        storm:turn_to_zombie(objects[204], strays)
        return taken())lua",
        "base start storm false; life.zone_look_now; base turn_to_zombie storm person_203 strays");

    // Its hours are read, not kept.
    const std::string hours = R"lua(
        local goes, begun, due, since = dead_air_x64_life_zone.hours("emission", 0)
        return tostring(goes) .. " " .. tostring(begun) .. " " .. tostring(due) .. " " .. tostring(since))lua";
    answers(game, "emission._delta, clock.s = 1000, 400 " + hours, "false nil 600 400");
    answers(game, "clock.s = 5000 " + hours, "false nil nil 5000");
    answers(game, "emission.started, emission.inited_time = true, moment(4990) " + hours, "true 10 nil nil");
    answers(game, "return tostring(dead_air_x64_life_zone.hours('a wind', 5))", "nil");
    answers(game, "return said()", "");
}

TEST(life_facade, the_invented_is_quiet_while_the_life_tells)
{
    const InventedGame game{"news", "task_target"};
    answers(game, "life.word_ready = true", "nothing");
    for (const char* const invented : {"monster_on_respawn", "npc_on_death_callback", "monster_on_death_callback",
             "DeathBySurge", "FoundCorpse", "FoundArtefact"})
        answers(game, std::string("local answer = dynamic_news_manager.get_dynamic_news():") + invented +
            "('one', 'two') return tostring(answer) .. taken()", "false");
    // What a script saw begins a story: who, whom, the thing and how much.
    answers(game, R"lua(
        local function numbered(id) return { id = function() return id end } end
        news, finder, other = dynamic_news_manager.get_dynamic_news(), numbered(201), numbered(202)
        bread = { section = function() return "bread" end })lua", "nothing");
    const std::pair<const char*, const char*> seen[]{
        {"FoundFood(finder, bread)", "life.air_happened found_food 201 65535 bread 0"},
        {"FoundMedicine(finder, bread)", "life.air_happened found_medicine 201 65535 bread 0"},
        {"BoughtItems(finder, other, { 'bread' })", "life.air_happened bought 201 202 bread 35"},
        {"KillWounded(finder, other, false)", "life.air_happened finishes 201 202  0"},
        {"KillWounded(finder, other, true)", "life.air_happened hostage 201 202  0"},
        {"KillWounded(other, finder, true)", ""}, // the first of them speaks alone
        {"RadioInHeli(finder, other)", "life.air_happened air_support 201 202  0"},
        {"GossipTaskRepeatTimeout('miller_task_1')", "life.air_happened work 65535 201  0"},
        {"GossipBounty()", ""}, // nobody is looked for
    };
    for (const auto& [call, step] : seen)
        answers(game, std::string("local answer = news:") + call + " return tostring(answer) .. ' ' .. taken()",
            std::string("false ") + step);
    answers(game, R"lua(
        knobs.war = true
        life.camps = { { place = 11, community = "the_tanners", squad = 101 },
            { place = 12, community = "the_pilots", squad = 102 } }
        xr_effects.drx_sl_setup_assault_local(db.actor, nil, { "the_raid_id", "the_tanners" })
        return taken())lua", "save_var the_raid_id 12; life.word_mark 12 true");
    answers(game, "return said()", "");
    answers(game, "xr_effects.drx_sl_setup_assault_mutant(db.actor, nil, { 'the_hunt_id' }) return taken()", "");
    answers(game, "return said()", "~ [LIFE] no target for the task the_hunt_id");
}

TEST(life_facade, jobs_are_given_by_the_table_or_by_the_life)
{
    const InventedGame game{"job"};
    const std::string who_has_what = R"lua(
        local list = {}
        for section, id in pairs(ford.npc_by_job_section) do list[#list + 1] = section .. " " .. id end
        table.sort(list)
        return table.concat(list, ", "))lua";
    const std::string both_look = R"lua(
        ford.npc_info, ford.npc_by_job_section = {}, {}
        for _, id in ipairs({ 203, 204 }) do
            objects[id].m_smart_terrain_id = 11
            ford.npc_info[id] = { se_obj = objects[id], stype = 0 }
        end
        ford:select_npc_job(ford.npc_info[203], true, false)
        ford:select_npc_job(ford.npc_info[204], true, false))lua";
    answers(game, R"lua(
        ford.is_on_actor_level = true
        ford.stalker_jobs = { { section = "logic@post", prior = 30 }, { section = "logic@fire", prior = 10 },
            { section = "logic@rest", prior = 10 } })lua" + both_look + who_has_what, "logic@fire 204, logic@post 203");

    // What ranks above the day is an obligation; the rest is as the life has it.
    answers(game, R"lua(
        life.lives = true
        life.seats = { post = 0, fire = 1, rest = 2 }
        life.wishes, life.does = { [203] = 1, [204] = 2 }, { [203] = 4, [204] = 4 })lua" + both_look + who_has_what,
        "logic@post 203, logic@rest 204");
    answers(game, "life.wishes[204] = 1 dead_air_x64_life_day.changed(204) " + who_has_what,
        "logic@fire 204, logic@post 203");

    // Whom a script gives a job keeps it, whatever the life has for him.
    answers(game, R"lua(
        local npc = { id = function() return 204 end }
        ford.npc_by_job_section["logic@fire"] = nil
        ford.npc_info[204].need_job = "logic@rest"
        ford:switch_to_desired_job(npc)
        dead_air_x64_life_day.changed(204))lua" + who_has_what, "logic@post 203, logic@rest 204");
    answers(game, "return taken()", "base switch_to_desired_job ford 204");
    answers(game, "return said()", "");
}

// ---- the scripts of an edition --------------------------------------------------------------------------------------

namespace
{
// Every name of the base scripts that the life reads, and every function it stands for, is in those of --game: a folder
// with its scripts unpacked, or a game. What we ship lies over them.
void the_edition_has_what_is_asked(const bool original)
{
    const char* const game = tests::game_folder();
    const fs::path folder = game ? fs::path(game) / "scripts" : fs::path();
    std::error_code error;
    const bool unpacked = game && fs::exists(folder / "sim_squad_scripted.script", error);
    if (!unpacked && !tests::mount_game(original))
        return;

    std::map<std::string, std::optional<Text>> read;
    const auto text_of = [&](const std::string& script) -> const std::optional<Text>& {
        const auto [found, first] = read.try_emplace(script);
        if (!first)
            return found->second;
        std::string text = file_text(shipped_data() / "scripts" / (script + ".script"));
        if (text.empty() && unpacked)
            text = file_text(folder / (script + ".script"));
        if (string_path path; text.empty() && !unpacked && FS.exist(path, "$game_scripts$", script.c_str(), ".script"))
        {
            IReader* file = FS.r_open(path);
            text.assign(static_cast<const char*>(file->pointer()), size_t(file->length()));
            FS.r_close(file);
        }
        if (!text.empty())
            found->second = without_comments(text, true);
        return found->second;
    };
    compare_with_base(text_of);

    std::map<std::string, std::set<std::string>> given;
    size_t asked = 0;
    for (const std::string script : facade_scripts)
    {
        const std::optional<Text>& own = text_of(script);
        const std::set<std::string> locals = locals_of(*own);
        for (const auto& [other, name] : references_of(*own))
        {
            if (locals.contains(other) || !text_of(other))
                continue;
            const auto [names, first] = given.try_emplace(other);
            if (first)
                names->second = names_of(*text_of(other));
            ++asked;
            CHECK(names->second.contains(name), "%s reads %s.%s", script.c_str(), other.c_str(), name.c_str());
        }

        // The game passes over a callback it does not know without a word.
        constexpr std::string_view call = "RegisterScriptCallback(\"";
        const std::optional<Text>& callbacks = text_of("axr_main");
        for (size_t at = own->text.find(call); callbacks && at != std::string::npos; at = own->text.find(call, at + 1))
        {
            const size_t first = at + call.size();
            const std::string name = own->text.substr(first, own->text.find('"', first) - first);
            const std::vector<size_t> uses = uses_of(*callbacks, name);
            const bool declared = std::ranges::any_of(uses, [&](const size_t use) {
                const size_t sign = callbacks->text.find_first_not_of(" \t", use + name.size());
                return sign != std::string::npos && callbacks->text[sign] == '=';
            });
            CHECK(declared, "%s listens for %s", script.c_str(), name.c_str());
        }
    }
    CHECK(asked > 100, "%zu names", asked);
}
} // namespace

TEST(life_facade_original, the_edition_has_what_is_asked) { the_edition_has_what_is_asked(true); }
TEST(life_facade_installed, the_edition_has_what_is_asked) { the_edition_has_what_is_asked(false); }
