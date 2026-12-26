// Copyright (c) 2026 Grizzly
// Released under the MIT licence, see License.txt
//
// The steps a stage takes for the particles of a page, made of its graph: what is needed and nothing else, in an order,
// with the numbers that make one effect differ from another set apart. Effects whose steps are the same share one code.
#pragma once

#include "Graph.h"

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
    // of a Call the first of its arguments.
    u32 a, b, c;

    bool operator==(const Step&) const = default;
};

struct Program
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
    std::vector<u32> constants;
    // Whether a constant is written into the video card's code: whole numbers and the commonest floats.
    std::vector<bool> built_in;
    u64 shape = 0; // of everything but the constants that are not built in

    bool empty() const { return writes.empty() && alive == no_node && steps.empty(); }
    bool asks() const { return !arguments.empty(); }
    bool same_shape(const Program& other) const;
};

// How many operands an operation has that are nodes or steps.
u32 operands_of(Op op);

// How many steps read a step's result.
std::vector<u32> count_uses(const Program& program);

Program assemble(const Graph& graph, std::span<const Output> outputs, Node alive, bool apart = false);
} // namespace effects
