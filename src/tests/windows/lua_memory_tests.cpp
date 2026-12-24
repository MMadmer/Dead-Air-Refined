// Copyright (c) 2026 Grizzly
// Released under the MIT licence, see License.txt
//
// LuaJIT is built without LJ_GC64, so every object of a script lives below 2 GB, where archives mapped bottom-up may leave
// no room. It keeps an arena of its own there (docs/dead-air/DEPENDENCIES.md): here everything else below 2 GB is taken
// away and the scripts must go on.
#include "xrCore/stdafx.h"

#include "tests/check.h"
#include "xrCore/Platform/Windows/Headers.h"

#include <lua.hpp>

#include <thread>

namespace
{
constexpr size_t mb = size_t(1) << 20;
// What stays free outside of the arena: a full arena turns to the system for the rest.
constexpr size_t spare = 96 * mb;

luaJIT_LowMem memory()
{
    luaJIT_LowMem info{};
    luaJIT_lowmem(&info);
    return info;
}

// Takes every free block below 2 GB but one.
void starve()
{
    static const bool taken = [] {
        constexpr uintptr_t top = 0x7ffe0000, step = 0x10000;
        size_t left = spare;
        MEMORY_BASIC_INFORMATION block;
        for (uintptr_t at = step; at < top && VirtualQuery(reinterpret_cast<void*>(at), &block, sizeof(block));
             at = uintptr_t(block.BaseAddress) + block.RegionSize)
        {
            if (block.State != MEM_FREE)
                continue;
            uintptr_t from = (at + step - 1) & ~(step - 1);
            const uintptr_t to = std::min(uintptr_t(block.BaseAddress) + block.RegionSize, top);
            if (left && to > from && to - from > left)
                from += std::exchange(left, 0);
            if (to > from)
                VirtualAlloc(reinterpret_cast<void*>(from), to - from, MEM_RESERVE, PAGE_NOACCESS);
        }
        return true;
    }();
    (void)taken;
}

struct State
{
    lua_State* state{luaL_newstate()};
    State()
    {
        if (state)
            luaL_openlibs(state);
    }
    ~State()
    {
        if (state)
            lua_close(state);
    }
    // The error of a chunk, or nothing.
    std::string run(const char* chunk)
    {
        if (!state)
            return "no state";
        std::string error;
        if (luaL_dostring(state, chunk))
            error = lua_tostring(state, -1);
        lua_settop(state, 0);
        return error;
    }
};

// Small objects and long strings take different ways to memory.
constexpr char work[] = R"(
    keep = {}
    for i = 1, 200000 do keep[i] = { i, tostring(i), x = i * 0.5 } end
    for i = 1, 48 do keep[#keep + 1] = string.rep(string.char(65 + i % 26), 4 * 1024 * 1024) .. i end
    local sum = 0
    for i = 1, 200000 do sum = sum + keep[i][1] end
    assert(sum == 200000 * 200001 / 2)
)";
constexpr char let_go[] = "keep = nil collectgarbage() collectgarbage()";
} // namespace

TEST(lua_memory, scripts_live_in_the_arena)
{
    luaJIT_LowMem info{};
    CHECK(luaJIT_lowmem(&info) > 0 && info.reserved >= 512 * mb, "%zu MB are reserved", info.reserved / mb);
    starve();
    {
        State lua;
        const std::string error = lua.run(work);
        CHECK(error.empty(), "%s", error.c_str());
        info = memory();
        CHECK(info.used >= 192 * mb && !info.outside, "%zu MB of the arena, %zu MB outside", info.used / mb, info.outside / mb);
        CHECK(lua.run(let_go).empty());
        info = memory();
        CHECK(info.used < 64 * mb, "%zu MB are kept after a collection", info.used / mb);
    }
    CHECK(!memory().used, "a closed state gives everything back");
}

TEST(lua_memory, a_full_arena_is_an_error_of_the_script)
{
    starve();
    {
        State lua;
        // (Out of memory in the middle of a compiled trace is another matter.)
        const std::string error = lua.run(R"(
            jit.off()
            local hog = {}
            for i = 1, 100000 do hog[i] = string.rep("x", 8 * 1024 * 1024) .. i end
        )");
        CHECK(error.contains("memory"), "'%s'", error.c_str());
        const luaJIT_LowMem info = memory();
        CHECK(info.used + 32 * mb >= info.reserved, "the arena is used up first: %zu of %zu MB", info.used / mb, info.reserved / mb);
        CHECK(info.outside && info.outside <= spare, "then what is left outside: %zu MB", info.outside / mb);
    }
    const luaJIT_LowMem info = memory();
    CHECK(!info.used && !info.outside, "a closed state gives everything back");
    State next;
    const std::string error = next.run(work);
    CHECK(error.empty(), "the next state: %s", error.c_str());
}

TEST(lua_memory, two_threads_share_the_arena)
{
    starve();
    std::string errors[2];
    {
        std::jthread threads[2];
        for (int i = 0; i < 2; ++i)
        {
            threads[i] = std::jthread([&error = errors[i]] {
                for (int round = 0; round < 3 && error.empty(); ++round)
                {
                    State lua;
                    error = lua.run(work) + lua.run(let_go);
                }
            });
        }
    }
    CHECK(errors[0].empty() && errors[1].empty(), "'%s', '%s'", errors[0].c_str(), errors[1].c_str());
    CHECK(!memory().used, "nothing is left behind");
}
