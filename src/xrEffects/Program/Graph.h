// Copyright (c) 2026 Grizzly
// Released under the MIT licence, see License.txt
//
// What a stage of an effect computes, as a graph of numbers: every node is one number for each particle of a page, a
// vector is so many nodes. A node that is asked for twice is one, what can be computed now is, and nothing is computed
// that no result needs. The graph is what the machine code, the interpreter and the video card's program are made from.
#pragma once

#include "Op.h"

#include "xrCore/xrCore.h"

#include <span>
#include <vector>

namespace effects
{
// How often a node is a new number.
enum class Rate : u8
{
    Constant,
    Instance,
    Lane,
};

enum class Kind : u8
{
    Float,
    Int,
    Truth, // no bits or all of them
};

using Node = u32;
constexpr Node no_node = ~0u;

struct Code
{
    Op op;
    Kind kind;
    Rate rate;
    bool impure; // a call that must be made even if nobody reads its answers
    u32 a, b, c;

    bool operator==(const Code&) const = default;
};

enum class Target : u8
{
    Processor,
    Card,
};

class Graph
{
    std::vector<Code> m_codes;
    std::vector<Node> m_arguments;
    std::vector<u32> m_table; // of the codes by their contents, places + 1
    Target m_target;

    Node put(const Code& code);
    void grow_table();
    Node op(Op op, Kind kind, Node a, Node b = no_node, Node c = no_node);
    Node polynomial(Node x, std::span<const float> factors);

public:
    explicit Graph(Target target);

    Target target() const { return m_target; }
    std::span<const Code> codes() const { return m_codes; }
    const Code& operator[](Node node) const { return m_codes[node]; }
    std::span<const Node> arguments_of(const Code& call) const { return {m_arguments.data() + call.a, call.b}; }

    Node number(float value);
    Node whole(s32 value);
    Node truth(bool value);
    Node input(u32 slot, Kind kind);
    // A number of the one that is met: every lane meets one of its own.
    Node told(u32 slot, Kind kind);
    Node attribute(u32 slot, Kind kind);
    Node lane();

    bool is_constant(Node node) const { return m_codes[node].op == Op::Constant; }
    bool is_number(Node node, float value) const;
    float value_of(Node node) const;
    s32 whole_of(Node node) const { return s32(m_codes[node].a); }
    bool truth_of(Node node) const { return m_codes[node].a != 0; }

    Node add(Node a, Node b);
    Node subtract(Node a, Node b);
    Node multiply(Node a, Node b);
    Node divide(Node a, Node b);
    Node smaller(Node a, Node b);
    Node larger(Node a, Node b);
    Node root(Node a);
    Node floor(Node a);
    Node minus(Node a);
    Node positive(Node a); // without its sign
    Node with_sign(Node size, Node sign); // `size`, not below zero, with the sign of the other
    Node less(Node a, Node b);
    Node less_equal(Node a, Node b);
    Node equal(Node a, Node b);

    Node int_add(Node a, Node b);
    Node int_subtract(Node a, Node b);
    Node int_multiply(Node a, Node b);
    Node int_remainder(Node a, Node b); // with the sign of b
    Node int_smaller(Node a, Node b);
    Node int_larger(Node a, Node b);
    Node int_less(Node a, Node b);
    Node int_equal(Node a, Node b);
    Node both(Node a, Node b);
    Node either(Node a, Node b);
    Node differ(Node a, Node b);
    Node without(Node a, Node b);
    Node shift_left(Node a, u32 by);
    Node shift_right(Node a, u32 by);
    Node shift_right_signed(Node a, u32 by);
    Node opposite(Node truth);

    Node to_int(Node a);
    Node to_float(Node a);
    Node as_int(Node a);
    Node as_float(Node a);
    Node choose(Node condition, Node yes, Node no);
    Node table(Node index);

    Node sine(Node a);
    Node cosine(Node a);
    Node power2(Node a);
    Node logarithm2(Node a);
    Node power(Node base, Node exponent);
    Node arc_tangent2(Node y, Node x);
    Node arc_sine(Node a);
    Node arc_cosine(Node a);

    // 32 bits scattered over all numbers, and a float of 0 up to 1 out of such bits.
    Node scatter(Node bits);
    Node unit(Node bits);

    // The first argument is a truth: for whom the question is asked.
    Node call(u32 function, std::span<const Node> arguments, bool impure);
    Node answer(Node call, u32 which, Kind kind);

    // Nodes of another graph with all they are made of; each is changed to what it is here. `known` holds what the nodes
    // of that graph are in this one, no_node for those that have yet to be made.
    void copy(const Graph& from, std::span<Node* const> nodes, std::vector<Node>& known);
};
} // namespace effects
