// Copyright (c) 2026 Grizzly
// Released under the MIT licence, see License.txt
//
// What saves and scripts take for granted of the Lua runtime: the order in which pairs() walks a table (a script writes a
// save with one walk and reads it with another) and the bytes of marshal, which the .scoc of a save is made of.
#include "xrCore/stdafx.h"

#include "check.h"
#include "xrScriptEngine/Libraries/LuaLibraries.hpp"

#include <lua.hpp>

#include <algorithm>
#include <cerrno>
#include <chrono>
#include <filesystem>
#include <format>
#include <fstream>
#include <thread>
#include <vector>

extern "C" int luaopen_marshal(lua_State* state);

namespace
{
// A state with the libraries a game script has; what the scripts of a test share is made once in it.
struct Lua
{
    lua_State* state{luaL_newstate()};

    Lua()
    {
        luaL_openlibs(state);
        luaopen_marshal(state);
        lua_setglobal(state, "marshal");
        lua_pushcfunction(state, [](lua_State* L) {
            const bool ok = lua_toboolean(L, 1);
            CHECK(ok, "%s", lua_tostring(L, 2));
            return 0;
        });
        lua_setglobal(state, "check");
        run(R"(
            -- The bytes of a value made in steps of so many operations and read in pieces.
            function in_steps(value, constants, budget, piece)
                local encoder = constants and marshal.encode_begin(value, constants) or marshal.encode_begin(value)
                while not marshal.encode_step(encoder, budget) do end
                local size, pieces, done = marshal.encode_size(encoder), {}
                repeat
                    done, pieces[#pieces + 1] = marshal.encode_read(encoder, piece)
                until done
                local ended, rest = marshal.encode_read(encoder, piece)
                check(ended and rest == "", "a read after the end is empty")
                local bytes = table.concat(pieces)
                check(#bytes == size, "encode_size says how much there is to read")
                return bytes
            end

            -- The time of the game, the one userdata scripts keep in a save.
            local times = setmetatable({}, { __mode = "k" })
            local methods = {}
            function methods:set(...) times[self] = { ... } end
            game = {}
            function game.CTime()
                local time = newproxy(true)
                local meta = getmetatable(time)
                meta.__index = methods
                meta.__persist = function(self)
                    return string.format("local value=game.CTime();value:set(%d,%d,%d,%d,%d,%d,%d);return value",
                        unpack(times[self]))
                end
                times[time] = { 0, 0, 0, 0, 0, 0, 0 }
                return time
            end
            function time_parts(time) return table.concat(times[time], " ") end
        )");
    }
    ~Lua() { lua_close(state); }

    // Runs a chunk and returns the string it returns.
    std::string run(const char* chunk, const std::vector<std::string>& arguments = {})
    {
        lua_settop(state, 0);
        int status = luaL_loadstring(state, chunk);
        if (!status)
        {
            for (const std::string& a : arguments)
                lua_pushlstring(state, a.data(), a.size());
            status = lua_pcall(state, int(arguments.size()), 1, 0);
        }
        size_t size = 0;
        const char* text = lua_tolstring(state, -1, &size);
        CHECK(!status, "%s", text ? text : "an error that is no text");
        return !status && text ? std::string(text, size) : std::string();
    }
};

std::string hex(const std::string& bytes)
{
    std::string text;
    for (size_t i = 0; i < bytes.size(); ++i)
        text += std::format("{:02x}{}", u8(bytes[i]), i % 48 == 47 ? "\n" : "");
    return text + "\n";
}

std::string read_file(const std::filesystem::path& path)
{
    std::ifstream file(path, std::ios::binary);
    return {std::istreambuf_iterator<char>(file), {}};
}
} // namespace

TEST(lua, tables_are_walked_in_the_recorded_order)
{
    Lua lua;
    tests::golden("lua/table_order.txt", lua.run(R"(
        local lines = {}

        local function walk_keys(t)
            local walk = {}
            for key, value in pairs(t) do
                -- (A nested table prints as its address.)
                walk[#walk + 1] = tostring(key) .. "=" .. (type(value) == "table" and "table" or tostring(value))
            end
            return walk
        end

        -- Stands for the text of a long walk.
        local function digest(walk)
            local a, b = 1, 0
            for _, item in ipairs(walk) do
                for i = 1, #item do
                    a = (a + item:byte(i)) % 65521
                    b = (b + a) % 65521
                end
                a = (a + 32) % 65521
                b = (b + a) % 65521
            end
            return string.format("%d entries, adler %04x%04x", #walk, b, a)
        end

        local function line(name, walk) lines[#lines + 1] = name .. ": " .. table.concat(walk, " ") .. "\n" end

        -- The keys game scripts use, in the order of the source.
        local names = {}
        for _, key in ipairs({
            "id", "name", "section", "position", "level_vertex_id", "game_vertex_id", "story_id",
            "squad_id", "smart_terrain", "community", "rank", "reputation", "money", "health", "power",
            "radiation", "bleeding", "satiety", "thirst", "sleep", "psy_health", "task", "stage",
            "state", "timer", "x", "y", "z", "h", "p", "b", "a", "", "_", "1", "01", "one",
        }) do
            names[key] = #key
        end
        line("game keys", walk_keys(names))

        -- Every class of length the hash samples in its own way.
        local generated = {}
        for i = 1, 4096 do
            generated[string.rep(string.char(97 + i % 26), 1 + i % 23) .. i] = i
        end
        line("generated", { digest(walk_keys(generated)) })

        -- The array, the hash and the border between them.
        local mixed = {}
        for i = 1, 40 do mixed[i] = i end
        for i = 100, 60, -7 do mixed[i] = -i end
        for i = 1, 40 do mixed["k" .. i] = i end
        mixed[2.5], mixed[-1], mixed[0], mixed[true], mixed[false] = "float", "negative", "zero", "true", "false"
        line("mixed", { digest(walk_keys(mixed)) })

        -- A key taken out and put back: what is left of it decides its place.
        local churn = {}
        for i = 1, 300 do churn["slot_" .. i] = i end
        for i = 1, 300, 3 do churn["slot_" .. i] = nil end
        for i = 301, 420 do churn["slot_" .. i] = i end
        for i = 1, 300, 6 do churn["slot_" .. i] = -i end
        line("churn", { digest(walk_keys(churn)) })

        -- Growth: every new size orders the keys again.
        local grow, samples = {}, {}
        for i = 1, 2000 do
            grow["g" .. i * 7919 % 10007] = i
            if i == 3 or i == 17 or i == 129 or i == 1025 or i == 2000 then
                samples[#samples + 1] = digest(walk_keys(grow))
            end
        end
        line("growth", samples)

        -- Constructors: the table of the prototype, copied at run time.
        local records = {}
        for n = 1, 3 do
            local r = { id = n, name = "n" .. n, pos = { x = n, y = -n, z = 0 }, flags = { "a", "b", n }, alive = true }
            records[n] = table.concat(walk_keys(r), ",") .. "|" .. table.concat(walk_keys(r.pos), ",")
        end
        line("constructors", records)

        -- A walk taken up again with next().
        local resumed, key = {}, nil
        for i = 1, 5 do
            key = next(names, key)
            resumed[i] = tostring(key)
        end
        line("next", resumed)
        return table.concat(lines)
    )"));
}

// The fifth byte of a dump tells whether a function in it uses the bit operators, a reader without them refuses it then.
TEST(lua, a_function_made_many_times_is_dumped_as_what_it_is)
{
    Lua lua;
    const std::string marks = lua.run(R"(
        local function mark(f) return string.byte(string.dump(f), 5) end
        local made = {}
        for i = 1, 20 do made[i] = function(a) return a + i end end
        local function bits(a) return a | 3 end
        local function parent() return function(a) return a & 1 end end
        for i = 1, 20 do parent() end
        local read = loadstring(string.dump(bits))
        return string.format("%x %x %x %x %d", mark(made[20]), mark(bits), mark(parent), mark(read), read(4))
    )");
    CHECK(marks == "0 10 10 10 7", "%s", marks.c_str());
}

TEST(lua, the_libraries_of_the_scripts_hold_to_what_they_are_given)
{
    Lua lua;
    const int top = lua_gettop(lua.state);
    open_script_libraries(lua.state);
    CHECK(lua_gettop(lua.state) == top, "the libraries leave nothing on the stack");
    lua.run(R"(
        check(("  a b\t\n"):trim() == "a b", "trim")
        check(("  a "):trim_l() == "a " and ("  a "):trim_r() == "  a", "trim_l and trim_r")
        check((" one two"):trim_w() == "one" and (""):trim() == "" and ("  "):trim() == "", "words and blanks")

        local keys, values = table.keys({ a = 1 }), table.values({ a = 1 })
        check(#keys == 1 and keys[1] == "a" and #values == 1 and values[1] == 1, "keys and values")
        check(table.size({ 1, 2, a = 3 }) == 3 and table.size({}) == 0, "size")
        local key, value = table.random({ a = 7 })
        check(key == "a" and value == 7 and table.random({}) == nil, "random")

        local bytes = string.pack("<bHIzP", 1, 515, 7, "name", "text")
        local at, b, h, i, z, p = string.unpack(bytes, "<bHIzP")
        check(at == #bytes + 1 and b == 1 and h == 515 and i == 7 and z == "name" and p == "text", "there and back")
        check(string.unpack("\1\2", ">H") == 3 and select(2, string.unpack("\1\2", ">H")) == 258, "the other end first")

        -- What the bytes say of their own length is not believed.
        check(string.unpack("\255\255\255\255\255\255\255\255ab", "a") == 1, "a string longer than what is left")
        check(string.unpack("ab", "I") == 1 and string.unpack("ab", "A9") == 1 and string.unpack("ab", "x9") == 1, "past the end")
        check(string.unpack("ab", "b", 100) == 3 and string.unpack("ab", "b", -5) == 2, "a beginning outside of the text")
        check(not pcall(string.unpack, "ab", "A99999999999999999999"), "a count that is no int")
    )");
}

TEST(lua, scripts_work_with_files)
{
    Lua lua;
    open_script_files(lua.state);
    // The folder of the test has a name with Russian letters, in the text page of the game, as scripts have them.
    const std::string folder = tests::scratch_folder() + "\\lfs \xEF\xE0\xEF\xEA\xE0";
    Platform::remove_folder(folder.c_str());
    lua_pushstring(lua.state, folder.c_str());
    lua_setglobal(lua.state, "root");
    lua_pushinteger(lua.state, ENOTEMPTY);
    lua_setglobal(lua.state, "not_empty");
    lua.run(R"(
        check(lfs.attributes(root) == nil, "nothing is there yet")
        local none, said, code = lfs.attributes(root)
        check(none == nil and said:find("cannot obtain information from file", 1, true) and code == 2, "why")
        check(lfs.mkdir(root) == true and lfs.attributes(root, "mode") == "directory", "a folder is made")
        none, said, code = lfs.mkdir(root)
        check(none == nil and code == 17, "once")
        check(select(3, lfs.mkdir(root .. "/a/b")) == 2, "in one that is there")

        local name = root .. "/text.txt"
        local file = io.open(name, "wb")
        file:write("12345")
        check(lfs.lock(file, "w", 0, 5) == true and lfs.unlock(file, 0, 5) == true, "a part of a file is locked")
        check(select(2, lfs.setmode(file, "text")) == "binary" and select(2, lfs.setmode(file, "binary")) ~= nil, "modes")
        file:close()
        check(not pcall(lfs.lock, file, "w"), "a closed file")

        local all = lfs.attributes(name)
        check(all.mode == "file" and all.size == 5 and all.permissions:sub(1, 2) == "rw" and all.nlink == 1, "what it is")
        check(lfs.attributes(name, "size") == 5 and not pcall(lfs.attributes, name, "colour"), "one attribute")
        check(lfs.touch(name, 1000000000, 1100000000) == true, "touch")
        check(lfs.attributes(name, "access") == 1000000000 and lfs.attributes(name, "modification") == 1100000000, "times")
        check(lfs.touch(name) == true and math.abs(lfs.attributes(name, "modification") - os.time()) < 10, "now")
        check(lfs.symlinkattributes(name).target:sub(-8) == "text.txt" and lfs.symlinkattributes(name, "mode") == "file", "no link")
        check(lfs.link(name, root .. "/other.txt") == true and lfs.attributes(name, "nlink") == 2, "a second name")

        local names = {}
        for entry in lfs.dir(root) do names[#names + 1] = entry end
        check(table.concat(names, "|") == ".|..|other.txt|text.txt", "the names in a folder")
        local step, open = lfs.dir(root)
        check(open:next() == "." and step(open) == "..", "by hand")
        open:close()
        check(not pcall(step, open), "a closed folder")
        step, open = lfs.dir(root .. "/none")
        check(select(2, step(open)) ~= nil and not pcall(step, open), "a folder that is not there")

        local lock = lfs.lock_dir(root)
        check(lock and lfs.lock_dir(root) == nil, "a folder is locked once")
        lock:free()
        check(lfs.attributes(root .. "/lockfile.lfs") == nil and lfs.lock_dir(root):free() == nil, "and again")

        check(select(3, lfs.rmdir(root)) == not_empty and lfs.attributes(root), "a folder with files stays")
        check(select(3, lfs.rmdir(name)) == 20 and lfs.attributes(name), "a file is no folder")
        os.remove(name)
        os.remove(root .. "/other.txt")
        local before = lfs.currentdir()
        check(lfs.chdir(root) == true and lfs.currentdir() == root and lfs.chdir(before) == true, "the current folder")
        check(lfs.chdir(root .. "/none") == nil and lfs.currentdir() == before, "one that is not there")
        check(lfs.rmdir(root) == true and select(3, lfs.rmdir(root)) == 2, "an empty folder goes")
    )");
}

TEST(lua, marshal_writes_the_recorded_bytes)
{
    Lua lua;
    const std::string bytes = lua.run(R"(
        local shared = { answer = 42, [1] = true, [2] = false, [3] = "" }
        local time = game.CTime()
        time:set(2012, 5, 1, 12, 34, 56, 789)
        return marshal.encode({ -1.5, 1e300, "text\0with a zero", shared, shared, time, { { {} } }, [100] = "far", [2.5] = "between" })
    )");
    tests::golden("lua/marshal.txt", hex(bytes));
    lua.run(R"(
        local v = marshal.decode((...))
        check(v[1] == -1.5 and v[2] == 1e300 and v[3] == "text\0with a zero", "numbers and text")
        check(v[4] == v[5] and v[4].answer == 42 and v[4][2] == false, "one table twice is one table")
        check(time_parts(v[6]) == "2012 5 1 12 34 56 789", "a time")
        check(next(v[7][1][1]) == nil and v[100] == "far" and v[2.5] == "between", "nested and sparse tables")
    )", {bytes});
}

TEST(lua, marshal_in_steps_writes_the_same_bytes)
{
    Lua lua;
    lua.run(R"(
        local shared = { answer = 42, flags = { true, false, true } }
        -- (Made once: a function that is made again and again is dumped with a mark of that.)
        local value = 73
        local function made() return { value = value } end
        local persisted = setmetatable({}, { __persist = function() return made end })
        local time = game.CTime()
        time:set(2026, 8, 5, 12, 34, 56, 789)
        local root = {
            first = shared, second = shared, persisted = persisted, time = time, same_time = time,
            callback = function() return shared end, constant = print,
        }
        root.self = root
        root[shared] = shared.flags
        root[root.callback] = time
        local constants = { print }
        local whole = marshal.encode(root, constants)
        for _, budget in ipairs({ 1, 3, 32 }) do
            local bytes = in_steps(root, constants, budget, 7)
            check(bytes == whole, "the bytes of steps of " .. budget)
            local v = marshal.decode(bytes, constants)
            check(v.self == v, "a table that holds itself")
            check(v.first == v.second and v.callback() == v.first, "a table held twice and by a function")
            check(v.constant == print, "a constant is not written")
            check(v[v.first] == v.first.flags and v[v.callback] == v.time, "tables and functions as keys")
            check(v.time == v.same_time, "one userdata twice")
            check(v.persisted.value == 73, "a table that writes itself")
        end
        for length = 0, #whole - 1 do
            check(not pcall(marshal.decode, whole:sub(1, length)), "bytes cut after " .. length .. " are refused")
        end

        local large = {}
        for i = 1, 40000 do
            large[i] = { id = i, enabled = i % 3 == 0, name = "persistent_object_" .. i, position = { i * 0.25, i * 0.5, i * 0.75 } }
        end
        check(in_steps(large, nil, 256, 65536) == marshal.encode(large), "the bytes of a large table")
    )");
}

TEST(lua, marshal_leaves_nothing_of_a_run_that_did_not_end)
{
    Lua lua;
    lua.run(R"(
        local weak = setmetatable({}, { __mode = "v" })
        do
            local root = {}
            root.self = root
            weak[1] = root
            check(not marshal.encode_step(marshal.encode_begin(root), 1), "a step of one operation is not all")
        end
        for _ = 1, 4 do collectgarbage() end
        check(weak[1] == nil, "a run that was dropped keeps its value")

        local encoder = marshal.encode_begin(setmetatable({}, { __persist = function() error("on purpose") end }))
        check(not pcall(marshal.encode_step, encoder, 1), "an error of the value ends the step")
        local ok, message = pcall(marshal.encode_step, encoder, 1)
        check(not ok and tostring(message):find("previous step", 1, true), "and the run with it")
    )");
}

// The script that writes the storage of the scripts takes out what says nothing and writes the rest as marshal does.
TEST(lua, the_storage_of_the_scripts_is_written_whole)
{
    Lua lua;
    lua.run(R"(
        USE_MARSHAL, GAME_VERSION = true, "a version"
        db = { storage = {} }
        function is_empty(value) return next(value) == nil end
        function SendScriptCallback() end
        function printf() end
        assert(loadfile((...)))()

        local state = get_state()
        state.game_object[1] = { name = "empty" }
        state.game_object[2] = { name = "kept", list = {}, value = 1 }
        state.game_object[3] = { name = "stored" }
        state.se_object[4] = { name = "corpse", se_loot = {} }
        db.storage[3] = { pstor = { key = true }, pstor_ctime = {} }
        local written = CALifeStorageManager_capture_save("qa.scop")
        check(written and written == marshal.encode(state), "the bytes are the state's")
        check(state.game_object[1] == nil and state.game_object[2].list == nil, "what says nothing is not written")
        check(state.game_object[3].pstor_all.key and not state.game_object[3].pstor_ctime, "what an object stores goes with it")
        check(state.se_object[4].se_loot, "an empty body stays an empty body")

        USE_MARSHAL = false
        check(CALifeStorageManager_capture_save("qa.scop") == nil, "nothing is written without marshal")
    )", {tests::golden_folder() + "/../../../packaging/dead-air-x64/compatibility/gamedata/scripts/alife_storage_manager.script"});
}

TEST(lua, the_storage_of_a_players_save_is_read_and_written_in_steps)
{
    if (!tests::game_folder())
        return tests::skip("needs --game");
    std::vector<std::filesystem::path> saves;
    std::error_code error;
    for (const auto& file : std::filesystem::directory_iterator(std::filesystem::path(tests::game_folder()) / "appdata/savedgames", error))
    {
        if (file.path().extension() == ".scoc")
            saves.push_back(file.path());
    }
    if (saves.empty())
        return tests::skip("no saves in the folder of --game");
    std::ranges::sort(saves, std::greater{}, [](const auto& save) { return std::filesystem::file_size(save); });
    if (saves.size() > 4)
        saves.resize(4);
    for (const auto& save : saves)
    {
        Lua lua;
        const std::string name = save.filename().string();
        lua.run(R"(
            local bytes, name = ...
            local value = marshal.decode(bytes)
            check(type(value) == "table" and next(value) ~= nil, name .. " is read")
            local whole = marshal.encode(value)
            for _, budget in ipairs({ 1, 257 }) do
                check(in_steps(value, nil, budget, 65536) == whole, name .. ": the bytes of steps of " .. budget)
            end
        )", {read_file(save), name});
    }
}

TEST(lua, the_collector_works_in_the_time_a_frame_spares)
{
    Lua lua;
    lua_State* L = lua.state;
    const auto spare = [L] {
        int taken = 0;
        for (int frame = 0; frame < 10000; ++frame)
        {
            const int usec = luaJIT_gcspare(L, 1000);
            if (!usec)
                break;
            taken += usec;
        }
        return taken;
    };
    // The clock is calibrated over the first quarter of a second.
    luaJIT_gcframe(L, 1000);
    std::this_thread::sleep_for(std::chrono::milliseconds(300));
    luaJIT_gcframe(L, 1000);

    lua_gc(L, LUA_GCCOLLECT, 0);
    const int live = lua_gc(L, LUA_GCCOUNT, 0);
    CHECK(!luaJIT_gcspare(L, 1000), "a step between two cycles");

    lua_gc(L, LUA_GCSTOP, 0);
    lua.run("local list = {} for i = 1, 200000 do list[i] = { i } end return ''");
    lua_settop(L, 0);
    const int full = lua_gc(L, LUA_GCCOUNT, 0);
    CHECK(!luaJIT_gcspare(L, 1000), "a step of a stopped collector");

    lua_gc(L, LUA_GCRESTART, 0);
    CHECK(!luaJIT_gcspare(L, 0));
    // A cycle may take what was made during it for alive: the second one takes the rest.
    CHECK(spare() > 0);
    lua_gc(L, LUA_GCRESTART, 0);
    spare();
    const int left = lua_gc(L, LUA_GCCOUNT, 0);
    CHECK(left < live + (full - live) / 10, "%d KB live, %d with the garbage, %d left", live, full, left);
}
