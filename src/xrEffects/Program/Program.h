// Copyright (c) 2026 Grizzly
// Released under the MIT licence, see License.txt
//
// The steps a stage takes for the particles of a page, made of its graph: what is needed and nothing else, in an order,
// with the numbers that make one effect differ from another set apart. Effects whose steps are the same share one code.
#pragma once

#include "Graph.h"

#include <memory>
#include <span>
#include <vector>

namespace effects
{
constexpr u32 page_lanes = 64;    // particles in a page
constexpr u32 instance_lanes = 8; // instances of an effect in one

struct Output
{
    u32 slot;
    Node value;
};

struct Step
{
    Op op;
    Kind kind;
    u16 by; // of a shift, or which answer of a call
    // Steps before this one; of an Input and an Attribute `a` is the slot, of a Constant its place among the constants,
    // of a Call the first of its arguments. An Input with `b` has a number for each lane and not one for all.
    u32 a, b, c;

    bool operator==(const Step&) const = default;
};

// What programs that differ in their numbers alone have in common. There is one of each, however many effects run it.
struct Recipe
{
    struct Write
    {
        u32 slot;
        u32 step;
        bool operator==(const Write&) const = default;
    };

    std::vector<Step> steps;
    std::vector<u32> arguments; // of the calls, steps
    std::vector<Write> writes;
    bool apart = false;  // the writes go to a page of their own and not into the one that is read
    u32 alive = no_node; // the step that says who lives on; none when all do
    // Whether a constant is written into the video card's code: whole numbers and the commonest floats.
    std::vector<bool> built_in;
    std::vector<u32> numbers; // those, and nothing in the places of the others
    u64 shape = 0;            // of all of it

    bool operator==(const Recipe&) const = default;
};

struct Program
{
    using Write = Recipe::Write;

    std::shared_ptr<const Recipe> recipe;
    std::vector<u32> constants;

    Program();
    Program(Recipe recipe, std::vector<u32> constants);
    const Recipe* operator->() const { return recipe.get(); }

    bool empty() const { return recipe->writes.empty() && recipe->alive == no_node && recipe->steps.empty(); }
    bool asks() const { return !recipe->arguments.empty(); }
    // Of a call, one that is the same for all and is known while the program is made; the one that says who asks is not counted.
    u32 argument_of(const Step& call, const u32 which) const { return constants[recipe->steps[recipe->arguments[call.a + 1 + which]].a]; }
};

// How many operands an operation has that are nodes or steps.
u32 operands_of(Op op);

// How many steps read a step's result.
std::vector<u32> count_uses(const Program& program);

Program assemble(const Graph& graph, std::span<const Output> outputs, Node alive, bool apart = false);
} // namespace effects
