// Copyright (c) 2026 Grizzly
// Released under the MIT licence, see License.txt
#pragma once

#include "object/parts/object_parts.h"

#include <atomic>

struct lua_State;

namespace Parts
{
// The tables `part_scripts` names, each once and in its order: <script>.<table>. What is none goes to `strange`.
[[nodiscard]] xr_vector<xr_string> script_tables(pcstr list, xr_vector<xr_string>& strange);

// The scripts of modules at an object, beside the one of script_binding: a table of methods for each name in `part_scripts`
// (docs/dead-air/MODDING.md, "Scripts of an object"). The tables and what they have at each object live in Lua, in
// script/object_scripts_script.cpp; this is who tells them the moments, and only those somebody there has a method for.
// On the game's thread alone: a question about taking from another one gets the last answer.
class Script final : public ObjectPart
{
    shared_str m_tables; // with a space between
    mutable u32 m_moments{};
    mutable u32 m_ask_again{};
    mutable std::atomic_bool m_free{true};
    bool m_there{};

public:
    static constexpr pcstr part_name = "script";
    explicit Script(CGameObject& object) : ObjectPart(object) {}

    void load(pcstr section) override;
    void spawned() override;
    void leaving() override;
    void think(u32 dt) override;
    void hit(SHit& hit) override;
    [[nodiscard]] bool can_be_taken() const override;

    // What the scripts of an object have a word at. Lua answers every moment with a mask of it; the last is for taking alone.
    enum Moment : u32
    {
        Thinks = 1 << 0,
        MindsHits = 1 << 1,
        MindsTaking = 1 << 2,
        Refuses = 1 << 3,
    };

    // A new state of Lua. `dispatcher` is the reference of function(moment, id, ...) -> mask in its registry.
    static void Enter(lua_State* state, int dispatcher);
};
} // namespace Parts
