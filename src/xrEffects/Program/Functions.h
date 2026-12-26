// Copyright (c) 2026 Grizzly
// Released under the MIT licence, see License.txt
//
// What the programs of effects may ask the world, and who answers.
#pragma once

#include "Graph.h"

#include "xrCore/xrCore.h"

#include <span>
#include <string_view>

namespace effects
{
struct Body;
struct World;
struct Teller;
struct Cells;

// What the effect of a page is on.
struct Holder
{
    const Body* body; // none for an effect that is on nothing with a body
    Fvector position, velocity;
};

// What the world is asked for the particles of a page, in columns of `lanes` numbers.
struct Question
{
    const World* world;
    Teller* teller; // takes in what the particles tell and play
    const float* instance;         // of the effect's instance the page is of, the numbers `instance_lanes` apart
    const Holder* holder;          // none for the effect's own programs
    const Cells* grids;            // of the instance, by the numbers of the emitters; none when it has none
    u32 lanes;
    const u32* asked;              // all bits for who asks
    const float* const* arguments;
    u32 argument_count;
    float* const* answers;         // null for one nobody reads
    u32 answer_count;
};
using Answerer = void (*)(const Question& question);

struct FunctionValue
{
    Kind kind;
    u8 width;
};

struct WorldFunction
{
    std::string_view name;
    std::span<const FunctionValue> arguments;
    u32 needed; // of them: the others are 0 when they are not given
    std::span<const FunctionValue> answers; // with names of their own: ray(...).normal
    std::span<const std::string_view> answer_names;
    bool impure;        // it does something: it is asked even if nobody reads the answers
    Answerer processor; // null for what only the video card knows
    bool card;          // whether the video card answers it too
};

// Those every world has: what a particle tells (the number of the event, then its record), an effect it plays (the number of
// the effect, a place, a rotation, a velocity and a size; a ticket is answered), one it takes along (the ticket and the same)
// and one it ends (the ticket). Then what the cells of a grid are asked (Grid.h).
constexpr u32 world_event = 0;
constexpr u32 world_play = 1;
constexpr u32 world_carry = 2;
constexpr u32 world_end = 3;
constexpr u32 world_body = 8;
constexpr u32 world_cells = 17;
constexpr u32 world_sample = 18;
constexpr u32 world_pour = 19;
constexpr u32 world_beside = 20;
constexpr u32 world_ground = 9; // the first of those crowds ask

const WorldFunction& world_function(u32 number);
// What a kind of places or lanes is known by, whose names are text; 0 for "any".
u32 number_of_kind(std::string_view name);
// no_node for a name no function has.
u32 find_world_function(std::string_view name);
} // namespace effects
