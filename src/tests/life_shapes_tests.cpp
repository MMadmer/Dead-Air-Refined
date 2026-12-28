// Copyright (c) 2026 Grizzly
// Released under the MIT licence, see License.txt
//
// Who decides (docs/dead-air/LIFE.md, 4): the text of the scripts' functions compared by what it
// says, and every shape in which somebody changes one, over invented scripts and the game's own script machine. With a
// game: in an unmodified installation the life decides everything.
//
// The digests of the base content (dead_air_x64_life_decisions.ltx) are written by the same code, over the scripts of
// the folders and, as in the game, over those that lie beside the data file:
//     GrizzlyTests --as life_digests <data file> <folder of scripts> [<folder of scripts of another edition> ...]

#include "Common/Common.hpp"
#include "xrEngine/stdafx.h"

#include "xrGame/run/life_decisions.h"
#include "xrScriptEngine/script_engine.hpp"
#include "xrScriptEngine/script_space.hpp"
#include "xrScriptEngine/script_text.hpp"

#include "check.h"

#include <algorithm>
#include <cstring>
#include <filesystem>
#include <format>
#include <fstream>
#include <iterator>
#include <map>
#include <memory>
#include <set>
#include <sstream>
#include <string>
#include <system_error>
#include <tuple>
#include <vector>

namespace
{
using LifeDecisions::Decision;
using ScriptText::Library;
using ScriptText::Script;

constexpr const char* data_name = "dead_air_x64_life_decisions.ltx";
constexpr const char* texts_section = "\n[texts]";

// ---- the data file --------------------------------------------------------------------------------------------------

struct Judged
{
    std::string row; // the decision, or "repairs"
    std::string function;
    xr_set<xr_string> asked;
};

struct Data
{
    std::vector<Judged> functions;
    std::map<std::string, std::set<u64>> texts; // by plain names
};

std::string trimmed(const std::string& text)
{
    const size_t begin = text.find_first_not_of(" \t\r"), end = text.find_last_not_of(" \t\r");
    return begin == std::string::npos ? std::string() : text.substr(begin, end - begin + 1);
}

std::vector<std::string> list_of(const std::string& values)
{
    std::vector<std::string> list;
    std::istringstream items(values);
    for (std::string item; std::getline(items, item, ',');)
    {
        if (item = trimmed(item); !item.empty())
            list.push_back(item);
    }
    return list;
}

Data read_data(const std::string& text)
{
    std::map<std::string, std::map<std::string, std::string>> sections;
    std::string section;
    std::istringstream lines(text);
    for (std::string line; std::getline(lines, line);)
    {
        line = trimmed(line.substr(0, line.find(';')));
        if (line.starts_with('['))
            section = line.substr(1, line.find(']') - 1);
        else if (!line.empty())
        {
            const size_t equals = line.find('=');
            sections[section][trimmed(line.substr(0, equals))] =
                equals == std::string::npos ? std::string() : trimmed(line.substr(equals + 1));
        }
    }

    const auto asked_of = [&sections](const std::string& asks) {
        xr_set<xr_string> asked;
        for (const auto& [name, nothing] : sections["asked"])
            asked.insert(ScriptText::Plain(name));
        for (const std::string& name : list_of(asks))
            asked.insert(ScriptText::Plain(name));
        return asked;
    };
    Data data;
    for (const auto& [function, asks] : sections["repairs"])
        data.functions.push_back({"repairs", function, asked_of(asks)});
    for (const auto& [name, rows] : sections)
    {
        if (const auto functions = rows.find("functions"); functions != rows.end())
        {
            const auto asks = rows.find("asks");
            const xr_set<xr_string> asked = asked_of(asks == rows.end() ? std::string() : asks->second);
            for (const std::string& function : list_of(functions->second))
                data.functions.push_back({name, function, asked});
        }
    }
    for (const auto& [name, digests] : sections["texts"])
    {
        for (const std::string& digest : list_of(digests))
            data.texts[ScriptText::Plain(name).c_str()].insert(std::stoull(digest, nullptr, 16));
    }
    return data;
}

// The part written by hand, and after it a row for every name its functions reach in any of the editions.
std::string with_texts(const std::string& data, const std::vector<Library>& editions, std::vector<std::string>& faults)
{
    std::map<std::string, std::set<u64>> texts;
    for (const Library& edition : editions)
    {
        for (const Judged& judged : read_data(data).functions)
        {
            xr_vector<xr_string> reached;
            if (!edition.digest(judged.function.c_str(), &reached, judged.asked))
                faults.push_back(std::format("{} of {}: {}", judged.function, judged.row,
                    reached.empty() ? "there is none" : std::format("{} cannot be told", reached.back().c_str())));
            for (const xr_string& name : reached)
                texts[ScriptText::Plain(name).c_str()].insert(edition.function(name.c_str())->own);
        }
    }

    const std::string line_end = data.contains("\r\n") ? "\r\n" : "\n";
    std::string text = data.substr(0, data.find(texts_section)) + texts_section + line_end;
    for (const auto& [name, digests] : texts)
    {
        text += name + " =";
        for (const u64 digest : digests)
            text += std::format("{} 0x{:016x}", digest == *digests.begin() ? "" : ",", digest);
        text += line_end;
    }
    return text;
}

std::string read_file(const std::filesystem::path& path)
{
    std::ifstream file(path, std::ios::binary);
    return {std::istreambuf_iterator<char>(file), {}};
}

// The game names its scripts by their files, and the first of them by what all others see.
size_t add_scripts(Library& library, const std::filesystem::path& folder)
{
    size_t scripts = 0;
    std::error_code error;
    for (const auto& entry : std::filesystem::directory_iterator(folder, error))
    {
        if (entry.path().extension() != ".script")
            continue;
        const std::string name = entry.path().stem().string();
        library.add(name == "_g" ? "_G" : name.c_str(), read_file(entry.path()));
        ++scripts;
    }
    return scripts;
}

// Ours are read over those of the game, but for the ones that give way to a mod's: `yielding` is a game where a mod has
// every one of them.
size_t add_own_scripts(Library& library, const std::filesystem::path& folder, const bool yielding)
{
    size_t scripts = 0;
    for (const auto& entry : std::filesystem::directory_iterator(folder))
    {
        if (entry.path().extension() != ".script")
            continue;
        const std::string text = read_file(entry.path());
        if (yielding && text.starts_with("-- Gives way to the script of a mod."))
            continue;
        library.add(entry.path().stem().string().c_str(), text);
        ++scripts;
    }
    return scripts;
}

int write_digests(const int argc, char** argv)
{
    if (argc < 2)
    {
        printf("life_digests <data file> <folder of scripts> [<folder of scripts of another edition> ...]\n");
        return 1;
    }
    const std::filesystem::path file = std::filesystem::absolute(argv[0]);
    const std::string data = read_file(file);
    if (!data.contains(texts_section))
    {
        printf("%s has no [texts]\n", argv[0]);
        return 1;
    }

    std::vector<Library> editions;
    for (int i = 1; i < argc; ++i)
    {
        for (const bool yielding : {false, true})
        {
            Library& edition = editions.emplace_back();
            const size_t scripts = add_scripts(edition, argv[i]);
            const size_t ours = add_own_scripts(edition, file.parent_path().parent_path() / "scripts", yielding);
            printf("%s: %zu scripts and %zu beside the data\n", argv[i], scripts, ours);
            if (!scripts || !ours)
                return 1;
        }
    }

    std::vector<std::string> faults;
    const std::string text = with_texts(data, editions, faults);
    for (const std::string& fault : faults)
        printf("%s\n", fault.c_str());
    if (!faults.empty())
        return 1;
    std::ofstream(file, std::ios::binary) << text;
    printf("%zu names written\n", read_data(text).texts.size());
    return 0;
}

const tests::Role life_digests{"life_digests", &write_digests};

// ---- invented scripts -----------------------------------------------------------------------------------------------

using Scripts = std::map<std::string, std::string>;

const Scripts base{
    {"_g", R"(function round(value)
	return math.floor(value + 0.5)
end
)"},
    {"brook", R"(local near = 40
local abs = math.abs
local lantern = lantern
local note

local function reach(one, other)
	return abs(lantern.far(one, other)) <= near
end

class "camp"

function camp:__init(beds)
	self.beds = beds
	self.taken = 0
	self.x = 0
	self.hour = 12
end

function camp:choose(guest)
	-- whoever is close and finds a bed
	if not reach(self, guest) then
		return "too far"
	end
	note = [[a line
and another]]
	return self:room() > 0 and lantern.open(self) == "open" and "yes" or "no"
end

function camp:room()
	return round(self.beds - self.taken)
end

function idle()
	return "nothing"
end
)"},
    {"lantern", R"(hours = { from = 6, till = 22 }
hours.till = 23

function far(one, other)
	return one.x - other.x
end

function open(place)
	return place.hour >= hours.from and place.hour < hours.till and "open" or "closed"
end

function unused()
	return 0
end
)"},
    {"own_way", R"(function install(decision)
	if decision == "squad_goal" then
		brook.camp.choose = function(self, guest)
			return "the life"
		end
	elseif decision == "place_owner" then
		lantern.open = function(place)
			return "open"
		end
	end
end
)"},
    {"visitor", R"(function wrap()
	local old = brook.camp.choose
	brook.camp.choose = function(self, guest)
		return "visitor and " .. old(self, guest)
	end
end

function help()
	lantern.far = function(one, other)
		return 0
	end
end
)"},
};

const std::string hand_written = R"(; invented
[life]
own_way

[asked]
lantern.unused

[squad_goal]
functions = brook.camp:choose
install   = own_way

[place_owner]
functions = lantern.open
install   = own_way

[repairs]
brook.idle

[texts]
)";

constexpr const char* choice = "brook.camp:choose";
constexpr const char* ask_the_camp = "return brook.camp(3):choose({ x = 10 })";

std::string replaced(std::string text, const std::string& from, const std::string& to)
{
    const size_t at = text.find(from);
    CHECK(at != std::string::npos && text.find(from, at + 1) == std::string::npos, "'%s' is there once", from.c_str());
    return at == std::string::npos ? text : text.replace(at, from.size(), to);
}

std::string with_returns(const std::string& text)
{
    std::string other;
    for (const char c : text)
        other += c == '\n' ? std::string("\r\n") : std::string(1, c);
    return other;
}

Scripts with(const std::string& script, const std::string& from, const std::string& to)
{
    Scripts scripts = base;
    scripts[script] = replaced(scripts[script], from, to);
    return scripts;
}

Scripts with_more(const std::string& script, const std::string& text)
{
    Scripts scripts = base;
    scripts[script] += text;
    return scripts;
}

Library library_of(const Scripts& scripts)
{
    Library library;
    for (const auto& [name, text] : scripts)
        library.add(name == "_g" ? "_G" : name.c_str(), text);
    return library;
}

u64 digest_of(const Scripts& scripts) { return library_of(scripts).digest(choice); }

// The name because of which the goal cannot be told.
std::string untold(const Scripts& scripts)
{
    xr_vector<xr_string> reached;
    const u64 digest = library_of(scripts).digest(choice, &reached);
    return digest || reached.empty() ? "" : reached.back().c_str();
}

// ---- the game's machine ---------------------------------------------------------------------------------------------

void export_the_life(lua_State*) { LifeDecisions::Begin(); }

// The next one to need the file system starts it anew.
void close_files()
{
    FS._destroy();
    FS.m_Flags.set(CLocatorAPI::flReady, false);
}

// A game of these scripts, up to where the life looks who decides.
class World
{
public:
    // No data at all: the file is not there.
    World(const Scripts& scripts, const std::string& data)
    {
        namespace fs = std::filesystem;
        const std::string root = m_folder.string() + "\\", config = (m_folder / "fsgame.ltx").string(),
                          empty = (m_folder / "empty.ltx").string();
        fs::create_directories(m_folder / "gamedata" / "scripts");
        fs::create_directories(m_folder / "gamedata" / "configs");
        for (const auto& [name, text] : scripts)
            write(m_folder / "gamedata" / "scripts" / (name + ".script"), text);
        if (!data.empty())
            write(m_folder / "gamedata" / "configs" / data_name, data);
        write(empty, "\r\n");
        write(config,
            "$app_data_root$ = false| false| " + root + "\r\n" +
                "$game_data$ = false| false| " + root + "| gamedata\\\r\n" +
                "$game_config$ = false| false| $game_data$| configs\\\r\n" +
                "$game_scripts$ = false| false| $game_data$| scripts\\| *.script\r\n" +
                "$logs$ = false| false| $app_data_root$| logs\\\r\n");
        close_files();
        FS._initialize(config.c_str());
        m_settings = std::make_unique<CInifile>(empty.c_str(), true, true, false);
        pSettingsGrizzly = m_settings.get();
        GEnv.ScriptEngine = xr_new<CScriptEngine>();
        GEnv.ScriptEngine->init(&export_the_life, true);
    }

    ~World()
    {
        LifeDecisions::End();
        xr_delete(GEnv.ScriptEngine);
        pSettingsGrizzly = nullptr;
        close_files();
        std::error_code error;
        std::filesystem::remove_all(m_folder, error);
    }

    // What a piece of a script answers.
    std::string ask(const char* code) const
    {
        lua_State* const L = GEnv.ScriptEngine->lua();
        const int top = lua_gettop(L);
        const bool failed = luaL_dostring(L, code);
        const char* const answer = lua_gettop(L) > top ? lua_tostring(L, -1) : nullptr;
        const std::string text = (failed ? "failed: " : "") + std::string(answer ? answer : "");
        lua_settop(L, top);
        return text;
    }

    void watch() const
    {
        for (int i = 0; i < 100; ++i)
            LifeDecisions::Watch();
    }

private:
    std::filesystem::path m_folder = std::filesystem::temp_directory_path() / "grizzly_tests_shapes";
    std::unique_ptr<CInifile> m_settings;

    static void write(const std::filesystem::path& path, const std::string& text)
    {
        std::ofstream(path, std::ios::binary) << text;
    }
};

// The rows of the invented game with the digests of its base content.
const std::string& base_data()
{
    static const std::string data = [] {
        std::vector<std::string> faults;
        std::vector<Library> editions;
        editions.push_back(library_of(base));
        const std::string text = with_texts(hand_written, editions, faults);
        CHECK(faults.empty(), "%s", faults.empty() ? "" : faults.front().c_str());
        return text;
    }();
    return data;
}

bool held(const Decision decision) { return LifeDecisions::HeldByScript(decision); }

// The scripts that are named, of the archives of the game.
void add_mounted_scripts(Library& library, const std::set<std::string>& scripts)
{
    for (const std::string& script : scripts)
    {
        string_path path;
        if (!FS.exist(path, "$game_scripts$", script == "_G" ? "_g" : script.c_str(), ".script"))
            continue;
        IReader* file = FS.r_open(path);
        library.add(script.c_str(), {static_cast<const char*>(file->pointer()), size_t(file->length())});
        FS.r_close(file);
    }
}

// In an installation nobody changed the life decides everything and every repair is made. --game is a game or a folder
// with its scripts unpacked.
void nobody_holds(const bool original)
{
    const std::filesystem::path own = GRIZZLY_TESTS_FOLDER "/../../packaging/dead-air-x64/compatibility/gamedata";
    const Data data = read_data(read_file(own / "configs" / data_name));
    CHECK(data.functions.size() > size_t(Decision::Count));
    if (data.texts.empty())
        return tests::skip("the digests are not written yet: --as life_digests");

    const char* const game = tests::game_folder();
    for (const bool yielding : {false, true})
    {
        Library library;
        if (!game || !add_scripts(library, std::filesystem::path(game) / "scripts"))
        {
            if (!tests::mount_game(original))
                return;
            std::set<std::string> scripts;
            for (const auto& [name, known] : data.texts)
                scripts.insert(name.substr(0, name.find('.')));
            add_mounted_scripts(library, scripts);
        }
        add_own_scripts(library, own / "scripts", yielding);

        for (const Judged& judged : data.functions)
        {
            xr_vector<xr_string> reached;
            const u64 digest = library.digest(judged.function.c_str(), &reached, judged.asked);
            CHECK(digest != 0, "%s: %s because of %s", judged.row.c_str(), judged.function.c_str(),
                reached.empty() ? "nothing" : reached.back().c_str());
            for (const xr_string& name : reached)
            {
                const auto known = data.texts.find(ScriptText::Plain(name).c_str());
                CHECK(known != data.texts.end() && known->second.contains(library.function(name.c_str())->own),
                    "%s: %s because of %s", judged.row.c_str(), judged.function.c_str(), name.c_str());
            }
        }
    }
}
} // namespace

// ---- texts ----------------------------------------------------------------------------------------------------------

TEST(life_shapes, a_function_and_all_it_reaches)
{
    const Library library = library_of(base);
    xr_vector<xr_string> reached;
    CHECK(library.digest(choice, &reached) != 0);
    CHECK(!reached.empty() && reached.front() == choice);
    std::set<std::string> names;
    for (const xr_string& name : reached)
        names.insert(name.c_str());
    const std::set<std::string> wanted{"_G.round", "brook.abs", "brook.camp:choose", "brook.camp:room", "brook.near",
        "brook.note", "brook.reach", "lantern.far", "lantern.hours", "lantern.hours.till", "lantern.open"};
    for (const std::string& name : wanted)
        CHECK(names.contains(name), "%s", name.c_str());
    CHECK(names.size() == wanted.size(), "%zu names", names.size());

    const Script::Function* const choose = library.function("brook.camp.choose");
    CHECK(choose && choose->line == 19 && !choose->data && !choose->local);
    const Script::Function* const reach = library.function("brook.reach");
    CHECK(reach && reach->line == 6 && reach->local);
    const Script::Function* const hours = library.function("lantern.hours");
    CHECK(hours && hours->data);
    CHECK(library.digest("brook.nobody", &reached) == 0 && reached.empty());
    CHECK(library.digest("nowhere.nobody") == 0);
}

TEST(life_shapes, what_says_the_same_is_the_same)
{
    const u64 digest = digest_of(base);
    Scripts scripts;
    for (const auto& [name, text] : base)
        scripts[name] = with_returns(text);
    CHECK(digest_of(scripts) == digest, "other line ends");
    CHECK(digest_of(with("brook", "-- whoever is close and finds a bed", "--[==[ two\nlines ]==]")) == digest);
    CHECK(digest_of(with("brook", "\t-- whoever is close and finds a bed\n", "")) == digest);
    CHECK(digest_of(with("brook", "abs(lantern.far(one, other)) <=", "abs( lantern . far(one,other) )\n<=")) == digest);
    CHECK(digest_of(with("brook", "\"too far\"", "'too far'")) == digest);
    CHECK(digest_of(with("brook", "return \"nothing\"", "return 5")) == digest, "another function of the file");
    CHECK(digest_of(with("lantern", "return 0", "return 5")) == digest, "another function of another file");
    CHECK(digest_of(with("brook", "local lantern = lantern\n", "")) == digest, "a name that is only repeated");
    CHECK(digest_of(with_more("visitor", "function open() return 1 end\n")) == digest, "the same name elsewhere");
}

TEST(life_shapes, whatever_is_changed_is_seen)
{
    const u64 digest = digest_of(base);
    const std::tuple<const char*, const char*, const char*> changes[]{
        {"brook", "return \"too far\"", "return \"yes\""},
        {"brook", "function camp:choose(guest)\n", "function camp:choose(guest)\n\tguest = guest or self\n"},
        {"brook", "<= near", "< near"},
        {"brook", "local near = 40", "local near = 50"},
        {"brook", "local abs = math.abs", "local abs = math.floor"},
        {"brook", "and another]]", "and one more]]"},
        {"brook", "self.beds - self.taken", "self.beds"},
        {"lantern", "one.x - other.x", "other.x - one.x"},
        {"lantern", "hours = { from = 6, till = 22 }", "hours = { from = 0, till = 22 }"},
        {"lantern", "hours.till = 23", "hours.till = 24"},
        {"_g", "value + 0.5", "value"},
    };
    std::set<u64> all{digest};
    for (const auto& [script, from, to] : changes)
        CHECK(all.insert(digest_of(with(script, from, to))).second && !all.contains(0), "%s: %s", script, to);

    Scripts less = base;
    less.erase("lantern");
    CHECK(all.insert(digest_of(less)).second, "without a script");
    CHECK(digest_of(with_more("brook", "function other(self)\n\tnote = 7\nend\n")) != digest,
        "a value of the file that others change");
}

TEST(life_shapes, what_cannot_be_told)
{
    const std::string distance = "function far(one, other)\n\treturn one.x - other.x\nend";
    const std::string other = "function unused()\n\treturn 0", nothing = "return \"nothing\"";
    CHECK(untold(with_more("brook", "function camp:choose(guest)\n\treturn \"yes\"\nend\n")) == choice);
    CHECK(untold(with_more("brook", "camp.choose = visitor.choose\n")) == "brook.camp.choose");
    CHECK(untold(with("lantern", distance, "if hours then\n" + distance + "\nend")) == "lantern.far");
    CHECK(untold(with("lantern", distance, "far = loadstring(\"return 0\")")) == "lantern.far");
    // Another function changes it while the game runs.
    CHECK(untold(with("lantern", other, "function unused()\n\tfar = function() return 0 end")) == "lantern.far");
    CHECK(untold(with("lantern", other, "function unused()\n\tfar = tonumber")) == "lantern.far");
    CHECK(untold(with("brook", nothing, "reach = function() return true end")) == "brook.reach");
    CHECK(untold(with("brook", nothing, "function reach() return true end")) == "brook.reach");
    // Its own locals are its own.
    CHECK(untold(with("lantern", other, "function unused()\n\tlocal far = tonumber\n\tfar = 1")).empty());
}

TEST(life_shapes, what_is_asked_anyway_does_not_count)
{
    const xr_set<xr_string> asked{"lantern.far", "brook.camp.room"};
    const Library library = library_of(base), other = library_of(with("lantern", "one.x - other.x", "0")),
                  third = library_of(with("brook", "self.beds - self.taken", "7"));
    xr_vector<xr_string> reached;
    const u64 digest = library.digest(choice, &reached, asked);
    CHECK(digest && digest != library.digest(choice));
    CHECK(std::ranges::find(reached, xr_string("lantern.far")) == reached.end());
    CHECK(std::ranges::find(reached, xr_string("_G.round")) == reached.end(), "only an asked one leads to it");
    CHECK(other.digest(choice, nullptr, asked) == digest && third.digest(choice, nullptr, asked) == digest);
}

TEST(life_shapes, a_text_that_is_no_script)
{
    const std::string& text = base.at("brook");
    for (size_t size = 0; size <= text.size(); ++size)
        CHECK(Script("brook", {text.data(), size}).functions().size() <= 12);
    CHECK(Script("brook", {text.data(), text.find("self:room()")}).functions().empty());
    CHECK(Script("brook", std::string_view("x = \"no end\nfunction f() end")).functions().empty());
    CHECK(Script("brook", std::string_view("x = [[no end\nfunction f() end")).functions().empty());
    CHECK(Script("brook", std::string_view("--[[no end\nfunction f() end")).functions().empty());
    CHECK(Script("brook", std::string_view("function f() end end")).functions().empty());
    CHECK(Script("brook", std::string_view("function f() end // of C\nx = 1 /* and\nthis */")).functions().size() == 2);
    for (const char bracket : {'(', '{', '['})
        CHECK(Script("brook", "function f() end x = " + std::string(200000, bracket)).functions().empty());
    std::string blocks = "function f() end";
    for (int i = 0; i < 100000; ++i)
        blocks += " do";
    CHECK(Script("brook", blocks).functions().empty());

    tests::Random random;
    Library library = library_of(base);
    for (int round = 0; round < 5000; ++round)
    {
        std::string broken = text;
        for (unsigned i = 0, count = 1 + random.below(4); i < count; ++i)
            broken[random.below(unsigned(broken.size()))] = char(random.below(256));
        library.add("brook", broken);
        xr_vector<xr_string> reached;
        (void)library.digest(choice, &reached);
    }
}

// ---- in the game's machine ------------------------------------------------------------------------------------------

TEST(life_shapes, the_life_decides_over_a_copy)
{
    Scripts copy;
    for (const auto& [name, text] : base)
        copy[name] = with_returns(text);
    for (const Scripts& scripts : {base, copy})
    {
        const World world(scripts, base_data());
        CHECK(world.ask(ask_the_camp) == "yes", "%s", world.ask(ask_the_camp).c_str());
        LifeDecisions::Settle();
        for (int again = 0; again < 2; ++again)
        {
            CHECK(!held(Decision::SquadGoal), "%s", LifeDecisions::Holder(Decision::SquadGoal));
            CHECK(!held(Decision::PlaceOwner), "%s", LifeDecisions::Holder(Decision::PlaceOwner));
            CHECK(!*LifeDecisions::Holder(Decision::SquadGoal));
            CHECK(LifeDecisions::IsBase("brook.idle"));
            CHECK(world.ask(ask_the_camp) == "the life", "%s", world.ask(ask_the_camp).c_str());
            world.watch();
        }
        CHECK(!LifeDecisions::IsBase("brook.camp:room"), "only what a row names is put right");
        CHECK(held(Decision::Emission), "it has no row");
        CHECK(!strcmp(LifeDecisions::Holder(Decision::Emission), data_name));
    }
}

TEST(life_shapes, a_changed_script_decides)
{
    struct Shape
    {
        const char* what;
        Scripts scripts;
        bool goal, owner;
        const char* holder; // of the goal
    };
    const std::string distance = "function far(one, other)\n\treturn one.x - other.x\nend";
    const std::string again = "function camp:choose(guest)\n\treturn \"no\"\nend\n";
    const Shape shapes[]{
        {"a line", with("brook", "return \"too far\"", "return \"no\", 1"), true, false, "brook.script:19"},
        {"a helper of the file", with("brook", "<= near", "< near"), true, false, "brook.script:6"},
        {"a helper elsewhere", with("lantern", "one.x - other.x", "other.x - one.x"), true, false, "lantern.script:4"},
        {"a helper of both", with("lantern", "place.hour >= hours.from and", ""), true, true, "lantern.script:8"},
        {"a table", with("lantern", "from = 6", "from = 7"), true, true, "lantern.script:1"},
        {"twice", with_more("brook", again), true, false, "brook.script:36"},
        {"in a condition", with("lantern", distance, "if hours then\n" + distance + "\nend"), true, false,
            "lantern.script:5"},
        {"by loadstring", with("lantern", distance, "far = loadstring(\"return 0\")"), true, false, "lantern.script:4"},
        {"by another script", with_more("lantern", "far = visitor.help\n"), true, false, "lantern.script:15"},
        {"nothing of it", with("lantern", "return 0", "return 5"), false, false, ""},
    };
    for (const Shape& shape : shapes)
    {
        const World world(shape.scripts, base_data());
        LifeDecisions::Settle();
        world.watch();
        CHECK(held(Decision::SquadGoal) == shape.goal && held(Decision::PlaceOwner) == shape.owner, "%s", shape.what);
        CHECK(!strcmp(LifeDecisions::Holder(Decision::SquadGoal), shape.holder), "%s: %s", shape.what,
            LifeDecisions::Holder(Decision::SquadGoal));
        const std::string answer = world.ask(ask_the_camp);
        CHECK((answer == "the life") == !shape.goal, "%s: %s", shape.what, answer.c_str());
        CHECK(LifeDecisions::IsBase("brook.idle"), "%s", shape.what);
    }

    const World world(with("brook", "return \"nothing\"", "return \"something\""), base_data());
    LifeDecisions::Settle();
    CHECK(!LifeDecisions::IsBase("brook.idle") && !held(Decision::SquadGoal), "a version of its own is not put right");
}

TEST(life_shapes, whoever_wraps_it_is_asked)
{
    {
        const World world(base, base_data());
        LifeDecisions::Settle();
        CHECK(world.ask("visitor.wrap()").empty());
        world.watch();
        CHECK(held(Decision::SquadGoal) && !held(Decision::PlaceOwner));
        CHECK(!strcmp(LifeDecisions::Holder(Decision::SquadGoal), "visitor.script:3"), "%s",
            LifeDecisions::Holder(Decision::SquadGoal));
        CHECK(world.ask(ask_the_camp) == "visitor and the life", "%s", world.ask(ask_the_camp).c_str());
    }
    // Who came before the life did is found as well.
    const World world(base, base_data());
    CHECK(world.ask("visitor.wrap()").empty());
    LifeDecisions::Settle();
    CHECK(held(Decision::SquadGoal) && !held(Decision::PlaceOwner));
    CHECK(!strcmp(LifeDecisions::Holder(Decision::SquadGoal), "visitor.script:3"), "%s",
        LifeDecisions::Holder(Decision::SquadGoal));
    CHECK(world.ask(ask_the_camp) == "visitor and yes", "%s", world.ask(ask_the_camp).c_str());
}

TEST(life_shapes, a_helper_given_while_the_game_runs)
{
    {
        const World world(base, base_data());
        LifeDecisions::Settle();
        world.watch();
        CHECK(!held(Decision::SquadGoal));
        CHECK(world.ask("visitor.help()").empty());
        world.watch();
        CHECK(held(Decision::SquadGoal) && !held(Decision::PlaceOwner));
        CHECK(!strcmp(LifeDecisions::Holder(Decision::SquadGoal), "visitor.script:9"), "%s",
            LifeDecisions::Holder(Decision::SquadGoal));
        CHECK(world.ask("return brook.camp(3):choose({ x = 1000 })") == "yes", "the base function with the new helper");
    }
    {
        const World world(base, base_data());
        LifeDecisions::Settle();
        CHECK(world.ask("lantern.far = nil").empty());
        world.watch();
        CHECK(held(Decision::SquadGoal), "a helper that is gone");
    }
    const World world(base, base_data());
    LifeDecisions::Settle();
    CHECK(world.ask("brook.idle = function() return \"else\" end").empty());
    CHECK(!LifeDecisions::IsBase("brook.idle"));
}

TEST(life_shapes, the_base_stays_where_the_life_fails)
{
    const std::string next = "\telseif decision == \"place_owner\"";
    const World world(with("own_way", next, "\t\terror(\"no\")\n" + next), base_data());
    LifeDecisions::Settle();
    CHECK(held(Decision::SquadGoal) && !held(Decision::PlaceOwner));
    CHECK(!strcmp(LifeDecisions::Holder(Decision::SquadGoal), "own_way.script"), "%s",
        LifeDecisions::Holder(Decision::SquadGoal));
    CHECK(world.ask(ask_the_camp) == "yes", "%s", world.ask(ask_the_camp).c_str());
}

TEST(life_shapes, without_the_data_the_scripts_decide)
{
    for (const std::string& data : {std::string(), hand_written})
    {
        const World world(base, data);
        LifeDecisions::Settle();
        for (u32 i = 0; i < u32(Decision::Count); ++i)
            CHECK(held(Decision(i)) && *LifeDecisions::Holder(Decision(i)));
        CHECK(!LifeDecisions::IsBase("brook.idle"));
        CHECK(world.ask(ask_the_camp) == "yes", "%s", world.ask(ask_the_camp).c_str());
    }
}

// ---- the base content -----------------------------------------------------------------------------------------------

TEST(life_shapes_original, nobody_holds_a_decision) { nobody_holds(true); }
TEST(life_shapes_installed, nobody_holds_a_decision) { nobody_holds(false); }
