// Copyright (c) 2026 Grizzly
// Released under the MIT licence, see License.txt
#include "stdafx.h"
#include "Graph.h"
#include "Tables.h"
#include "Program.h"

#include <algorithm>
#include <bit>
#include <cmath>
#include <numbers>

namespace effects
{
namespace
{
constexpr u32 sign_bit = 0x80000000u;

u64 hash_of(const Code& code)
{
    u64 h = u64(code.op) | u64(code.kind) << 8 | u64(code.a) << 16;
    h = (h ^ (u64(code.b) << 32 | code.c)) * 0x9e3779b97f4a7c15ull;
    h ^= h >> 32;
    return h * 0xd6e8feb86659fd93ull;
}

bool is_commutative(const Op op)
{
    switch (op)
    {
    case Op::Add:
    case Op::Multiply:
    case Op::Equal:
    case Op::IntAdd:
    case Op::IntMultiply:
    case Op::IntSmaller:
    case Op::IntLarger:
    case Op::IntEqual:
    case Op::And:
    case Op::Or:
    case Op::Xor: return true;
    default: return false;
    }
}

float as_float_bits(const u32 bits) { return std::bit_cast<float>(bits); }
u32 as_bits(const float value) { return std::bit_cast<u32>(value); }
s32 cut(const float value)
{
    return value >= -2147483648.f && value < 2147483648.f ? s32(value) : std::numeric_limits<s32>::min();
}

// What a node of constants is, by the rules of the processor's registers.
u32 computed(const Op op, const u32 a, const u32 b, const u32 c)
{
    const float x = as_float_bits(a), y = as_float_bits(b);
    const s32 i = s32(a), j = s32(b);
    const auto truth = [](const bool is) { return is ? ~0u : 0u; };
    switch (op)
    {
    case Op::Add: return as_bits(x + y);
    case Op::Subtract: return as_bits(x - y);
    case Op::Multiply: return as_bits(x * y);
    case Op::Divide: return as_bits(x / y);
    case Op::Smaller: return as_bits(x < y ? x : y);
    case Op::Larger: return as_bits(x > y ? x : y);
    case Op::Root: return as_bits(std::sqrt(x));
    case Op::Floor: return as_bits(std::floor(x));
    case Op::Less: return truth(x < y);
    case Op::LessEqual: return truth(x <= y);
    case Op::Equal: return truth(x == y);
    case Op::IntAdd: return a + b;
    case Op::IntSubtract: return a - b;
    case Op::IntMultiply: return a * b;
    case Op::IntSmaller: return u32(std::min(i, j));
    case Op::IntLarger: return u32(std::max(i, j));
    case Op::IntLess: return truth(i < j);
    case Op::IntEqual: return truth(i == j);
    case Op::And: return a & b;
    case Op::Or: return a | b;
    case Op::Xor: return a ^ b;
    case Op::Without: return a & ~b;
    case Op::ToInt: return u32(cut(x));
    case Op::ToFloat: return as_bits(float(i));
    case Op::AsInt:
    case Op::AsFloat: return a;
    case Op::Choose: return a ? b : c;
    default: NODEFAULT; return 0;
    }
}

constexpr float sine_factors[]{6.28318516f, -41.3416554f, 81.6010209f, -76.5501077f, 39.5388687f};
constexpr float power_factors[]{1.f, 0.693146925f, 0.24023055f, 0.0554802211f, 0.0096849761f, 0.00123843055f, 0.000218892224f};
constexpr float logarithm_factors[]{
    1.44269488f, -0.721347133f, 0.480921529f, -0.360720636f, 0.287676369f, -0.238536147f, 0.217249924f, -0.210173734f, 0.125558521f};
constexpr float tangent_factors[]{0.99999934f, -0.333298724f, 0.199466712f, -0.13909079f, 0.0964321142f, -0.0559248231f,
    0.0218709027f, -0.00405660626f};
constexpr float cosine_factors[]{
    1.57079617f, -0.214585269f, 0.0887556599f, -0.0488025691f, 0.0269000155f, -0.011146282f, 0.00229598802f};
constexpr float pi = std::numbers::pi_v<float>;
} // namespace

Graph::Graph(const Target target) : m_target(target)
{
    m_codes.reserve(256);
    m_table.resize(1024);
}

void Graph::grow_table()
{
    // Calls stand among the codes without having gone through the table.
    m_table.assign(std::bit_ceil(m_codes.size() * 2 + 1), 0);
    const size_t mask = m_table.size() - 1;
    for (u32 i = 0; i < m_codes.size(); ++i)
    {
        size_t at = hash_of(m_codes[i]) & mask;
        while (m_table[at])
            at = (at + 1) & mask;
        m_table[at] = i + 1;
    }
}

Node Graph::put(const Code& code)
{
    size_t mask = m_table.size() - 1;
    size_t at = hash_of(code) & mask;
    for (; m_table[at]; at = (at + 1) & mask)
        if (m_codes[m_table[at] - 1] == code)
            return m_table[at] - 1;

    m_codes.push_back(code);
    m_table[at] = u32(m_codes.size());
    if (m_codes.size() * 2 > m_table.size())
        grow_table();
    return Node(m_codes.size() - 1);
}

Node Graph::op(const Op op, const Kind kind, Node a, Node b, const Node c)
{
    const auto rate = [&](const Node node) { return node == no_node ? Rate::Constant : m_codes[node].rate; };
    const Rate rate_of_all = std::max({rate(a), rate(b), rate(c)});
    if (rate_of_all == Rate::Constant && op < Op::Table)
    {
        const auto bits = [&](const Node node) { return node == no_node ? 0 : m_codes[node].a; };
        return put({Op::Constant, kind, Rate::Constant, false, computed(op, bits(a), bits(b), bits(c)), 0, 0});
    }
    if (b != no_node && a > b && is_commutative(op))
        std::swap(a, b);
    return put({op, kind, rate_of_all, false, a, b, c});
}

Node Graph::number(const float value) { return put({Op::Constant, Kind::Float, Rate::Constant, false, as_bits(value), 0, 0}); }
Node Graph::whole(const s32 value) { return put({Op::Constant, Kind::Int, Rate::Constant, false, u32(value), 0, 0}); }
Node Graph::truth(const bool value) { return put({Op::Constant, Kind::Truth, Rate::Constant, false, value ? ~0u : 0u, 0, 0}); }
Node Graph::input(const u32 slot, const Kind kind) { return put({Op::Input, kind, Rate::Instance, false, slot, 0, 0}); }
Node Graph::told(const u32 slot, const Kind kind) { return put({Op::Input, kind, Rate::Lane, false, slot, 1, 0}); }
Node Graph::attribute(const u32 slot, const Kind kind) { return put({Op::Attribute, kind, Rate::Lane, false, slot, 0, 0}); }
Node Graph::lane() { return put({Op::Lane, Kind::Int, Rate::Lane, false, 0, 0, 0}); }

float Graph::value_of(const Node node) const { return as_float_bits(m_codes[node].a); }
bool Graph::is_number(const Node node, const float value) const { return is_constant(node) && value_of(node) == value; }

Node Graph::add(const Node a, const Node b)
{
    if (is_number(a, 0.f))
        return b;
    if (is_number(b, 0.f))
        return a;
    return op(Op::Add, Kind::Float, a, b);
}

Node Graph::subtract(const Node a, const Node b)
{
    if (is_number(b, 0.f))
        return a;
    if (a == b)
        return number(0.f);
    if (is_number(a, 0.f))
        return minus(b);
    return op(Op::Subtract, Kind::Float, a, b);
}

Node Graph::multiply(const Node a, const Node b)
{
    // (Nothing times zero is taken for nothing, though a number without end would not be.)
    if (is_number(a, 0.f) || is_number(b, 0.f))
        return number(0.f);
    if (is_number(a, 1.f))
        return b;
    if (is_number(b, 1.f))
        return a;
    if (is_number(a, -1.f))
        return minus(b);
    if (is_number(b, -1.f))
        return minus(a);
    return op(Op::Multiply, Kind::Float, a, b);
}

Node Graph::divide(const Node a, const Node b)
{
    if (is_number(a, 0.f))
        return a;
    if (is_constant(b) && value_of(b) != 0.f && std::isfinite(1.f / value_of(b)))
        return multiply(a, number(1.f / value_of(b)));
    return op(Op::Divide, Kind::Float, a, b);
}

Node Graph::smaller(const Node a, const Node b) { return a == b ? a : op(Op::Smaller, Kind::Float, a, b); }
Node Graph::larger(const Node a, const Node b) { return a == b ? a : op(Op::Larger, Kind::Float, a, b); }
Node Graph::root(const Node a) { return op(Op::Root, Kind::Float, a); }
Node Graph::floor(const Node a) { return op(Op::Floor, Kind::Float, a); }
Node Graph::minus(const Node a) { return as_float(differ(as_int(a), whole(s32(sign_bit)))); }
Node Graph::positive(const Node a) { return as_float(both(as_int(a), whole(s32(~sign_bit)))); }
Node Graph::with_sign(const Node size, const Node sign)
{
    return as_float(either(as_int(size), both(as_int(sign), whole(s32(sign_bit)))));
}
Node Graph::less(const Node a, const Node b) { return a == b ? truth(false) : op(Op::Less, Kind::Truth, a, b); }
Node Graph::less_equal(const Node a, const Node b) { return a == b ? truth(true) : op(Op::LessEqual, Kind::Truth, a, b); }
Node Graph::equal(const Node a, const Node b) { return a == b ? truth(true) : op(Op::Equal, Kind::Truth, a, b); }

Node Graph::int_add(const Node a, const Node b)
{
    if (is_constant(a) && !whole_of(a))
        return b;
    if (is_constant(b) && !whole_of(b))
        return a;
    return op(Op::IntAdd, Kind::Int, a, b);
}
Node Graph::int_subtract(const Node a, const Node b)
{
    return is_constant(b) && !whole_of(b) ? a : a == b ? whole(0) : op(Op::IntSubtract, Kind::Int, a, b);
}
Node Graph::int_multiply(const Node a, const Node b)
{
    for (const auto& [one, other] : {std::pair(a, b), std::pair(b, a)})
        if (is_constant(one))
        {
            const u32 value = m_codes[one].a;
            if (!value)
                return whole(0);
            if (std::has_single_bit(value))
                return shift_left(other, u32(std::countr_zero(value)));
        }
    return op(Op::IntMultiply, Kind::Int, a, b);
}
Node Graph::int_smaller(const Node a, const Node b) { return a == b ? a : op(Op::IntSmaller, Kind::Int, a, b); }
Node Graph::int_larger(const Node a, const Node b) { return a == b ? a : op(Op::IntLarger, Kind::Int, a, b); }
Node Graph::int_remainder(const Node a, const Node b)
{
    if (is_constant(b) && whole_of(b) > 0 && std::has_single_bit(u32(whole_of(b))))
        return both(a, whole(whole_of(b) - 1));
    // A float holds 24 bits of a quotient: the first turn leaves what the second one can tell exactly but for one more turn.
    Node rest = a;
    const Node by = to_float(b), most_float = number(2147483520.f);
    for (u32 i = 0; i < 2; ++i)
        rest = int_subtract(rest, int_multiply(b, to_int(smaller(floor(divide(to_float(rest), by)), most_float))));
    const Node none = whole(0), is_up = int_less(none, b), is_down = int_less(b, none);
    const Node before = either(both(is_up, int_less(rest, none)), both(is_down, int_less(none, rest)));
    const Node behind = either(both(is_up, opposite(int_less(rest, b))), both(is_down, opposite(int_less(b, rest))));
    return choose(before, int_add(rest, b), choose(behind, int_subtract(rest, b), rest));
}

Node Graph::int_less(const Node a, const Node b) { return a == b ? truth(false) : op(Op::IntLess, Kind::Truth, a, b); }
Node Graph::int_equal(const Node a, const Node b) { return a == b ? truth(true) : op(Op::IntEqual, Kind::Truth, a, b); }

Node Graph::both(const Node a, const Node b)
{
    for (const auto& [one, other] : {std::pair(a, b), std::pair(b, a)})
        if (is_constant(one))
        {
            if (!m_codes[one].a)
                return one;
            if (m_codes[one].a == ~0u)
                return other;
        }
    return a == b ? a : op(Op::And, m_codes[a].kind, a, b);
}
Node Graph::either(const Node a, const Node b)
{
    for (const auto& [one, other] : {std::pair(a, b), std::pair(b, a)})
        if (is_constant(one))
        {
            if (!m_codes[one].a)
                return other;
            if (m_codes[one].a == ~0u)
                return one;
        }
    return a == b ? a : op(Op::Or, m_codes[a].kind, a, b);
}
Node Graph::differ(const Node a, const Node b)
{
    if (is_constant(a) && !m_codes[a].a)
        return b;
    if (is_constant(b) && !m_codes[b].a)
        return a;
    return op(Op::Xor, m_codes[a].kind, a, b);
}
Node Graph::without(const Node a, const Node b)
{
    if (is_constant(b))
        return m_codes[b].a == ~0u ? put({Op::Constant, m_codes[a].kind, Rate::Constant, false, 0, 0, 0}) :
            !m_codes[b].a          ? a :
                                     both(a, put({Op::Constant, m_codes[a].kind, Rate::Constant, false, ~m_codes[b].a, 0, 0}));
    return op(Op::Without, m_codes[a].kind, a, b);
}
Node Graph::opposite(const Node a) { return without(truth(true), a); }

Node Graph::shift_left(const Node a, const u32 by)
{
    if (!by)
        return a;
    if (is_constant(a))
        return whole(s32(m_codes[a].a << by));
    return put({Op::ShiftLeft, Kind::Int, m_codes[a].rate, false, a, by, 0});
}
Node Graph::shift_right(const Node a, const u32 by)
{
    if (!by)
        return a;
    if (is_constant(a))
        return whole(s32(m_codes[a].a >> by));
    return put({Op::ShiftRight, Kind::Int, m_codes[a].rate, false, a, by, 0});
}
Node Graph::shift_right_signed(const Node a, const u32 by)
{
    if (!by)
        return a;
    if (is_constant(a))
        return whole(whole_of(a) >> by);
    return put({Op::ShiftRightSigned, Kind::Int, m_codes[a].rate, false, a, by, 0});
}

Node Graph::to_int(const Node a) { return op(Op::ToInt, Kind::Int, a); }
Node Graph::to_float(const Node a) { return op(Op::ToFloat, Kind::Float, a); }
Node Graph::as_int(const Node a)
{
    if (m_codes[a].kind == Kind::Int)
        return a;
    return m_codes[a].op == Op::AsFloat ? m_codes[a].a : op(Op::AsInt, Kind::Int, a);
}
Node Graph::as_float(const Node a)
{
    if (m_codes[a].kind == Kind::Float)
        return a;
    return m_codes[a].op == Op::AsInt && m_codes[m_codes[a].a].kind == Kind::Float ? m_codes[a].a : op(Op::AsFloat, Kind::Float, a);
}

Node Graph::choose(const Node condition, const Node yes, const Node no)
{
    if (is_constant(condition))
        return truth_of(condition) ? yes : no;
    if (yes == no)
        return yes;
    // Choices of truths and of nothing need no choice.
    const Kind kind = m_codes[yes].kind;
    if (kind == Kind::Truth)
        return either(both(condition, yes), without(no, condition));
    if (is_constant(no) && !m_codes[no].a)
    {
        const Node bits = both(as_int(condition), as_int(yes));
        return kind == Kind::Float ? as_float(bits) : bits;
    }
    return op(Op::Choose, kind, condition, yes, no);
}

Node Graph::table(const Node index)
{
    return is_constant(index) ? number(tables::begin()[whole_of(index)]) : op(Op::Table, Kind::Float, index);
}

Node Graph::polynomial(const Node x, const std::span<const float> factors)
{
    Node sum = number(factors.back());
    for (size_t i = factors.size() - 1; i--;)
        sum = add(multiply(sum, x), number(factors[i]));
    return sum;
}

Node Graph::cosine(const Node a)
{
    if (is_constant(a))
        return number(std::cos(value_of(a)));
    if (m_target == Target::Card)
        return op(Op::Cosine, Kind::Float, a);
    // Turns, from the nearest whole one; the rest within a quarter of a turn, where the sine is a short polynomial.
    const Node turns = multiply(a, number(0.5f / pi));
    const Node rest = subtract(turns, floor(add(turns, number(0.5f))));
    const Node quarter = subtract(number(0.25f), positive(rest));
    return multiply(quarter, polynomial(multiply(quarter, quarter), sine_factors));
}

Node Graph::sine(const Node a)
{
    if (is_constant(a))
        return number(std::sin(value_of(a)));
    if (m_target == Target::Card)
        return op(Op::Sine, Kind::Float, a);
    const Node turns = multiply(a, number(0.5f / pi));
    const Node rest = subtract(turns, floor(add(turns, number(0.5f))));
    const Node size = positive(rest);
    const Node folded = with_sign(subtract(number(0.25f), positive(subtract(size, number(0.25f)))), rest);
    return multiply(folded, polynomial(multiply(folded, folded), sine_factors));
}

Node Graph::power2(const Node a)
{
    if (is_constant(a))
        return number(std::exp2(value_of(a)));
    if (m_target == Target::Card)
        return op(Op::Power2, Kind::Float, a);
    const Node held = smaller(larger(a, number(-126.f)), number(127.99f));
    const Node down = floor(held);
    const Node scale = as_float(shift_left(int_add(to_int(down), whole(127)), 23));
    return multiply(polynomial(subtract(held, down), power_factors), scale);
}

Node Graph::logarithm2(const Node a)
{
    if (is_constant(a))
        return number(std::log2(value_of(a)));
    if (m_target == Target::Card)
        return op(Op::Logarithm2, Kind::Float, a);
    // The number as 2 to a whole power times one between the root of a half and the root of two.
    const Node bits = as_int(larger(a, number(1.17549435e-38f)));
    const Node power = shift_right_signed(int_subtract(bits, whole(0x3f3504f3)), 23);
    const Node rest = subtract(as_float(int_subtract(bits, shift_left(power, 23))), number(1.f));
    return add(multiply(rest, polynomial(rest, logarithm_factors)), to_float(power));
}

Node Graph::power(const Node base, const Node exponent)
{
    if (is_constant(exponent))
    {
        const float e = value_of(exponent);
        if (is_constant(base))
            return number(value_of(base) > 0.f ? std::pow(value_of(base), e) : e == 0.f ? 1.f : 0.f);
        const Node held = larger(base, number(0.f));
        if (e == 0.f)
            return number(1.f);
        if (e == 1.f)
            return held;
        if (e == 0.5f)
            return root(held);
        if (e == 2.f)
            return multiply(held, held);
        if (e == 3.f)
            return multiply(multiply(held, held), held);
        if (e == 4.f)
        {
            const Node square = multiply(held, held);
            return multiply(square, square);
        }
    }
    return choose(less(number(0.f), base), power2(multiply(exponent, logarithm2(base))), number(0.f));
}

Node Graph::arc_tangent2(const Node y, const Node x)
{
    if (is_constant(x) && is_constant(y))
        return number(std::atan2(value_of(y), value_of(x)));
    if (m_target == Target::Card)
        return op(Op::ArcTangent2, Kind::Float, y, x);
    const Node wide = positive(x), high = positive(y);
    const Node ratio = divide(smaller(wide, high), larger(larger(wide, high), number(1.17549435e-38f)));
    Node angle = multiply(ratio, polynomial(multiply(ratio, ratio), tangent_factors));
    angle = choose(less(wide, high), subtract(number(pi / 2), angle), angle);
    angle = choose(less(x, number(0.f)), subtract(number(pi), angle), angle);
    return with_sign(angle, y);
}

Node Graph::arc_cosine(const Node a)
{
    if (is_constant(a))
        return number(std::acos(std::clamp(value_of(a), -1.f, 1.f)));
    if (m_target == Target::Card)
        return op(Op::ArcCosine, Kind::Float, smaller(larger(a, number(-1.f)), number(1.f)));
    const Node size = smaller(positive(a), number(1.f));
    const Node angle = multiply(root(subtract(number(1.f), size)), polynomial(size, cosine_factors));
    return choose(less(a, number(0.f)), subtract(number(pi), angle), angle);
}

Node Graph::arc_sine(const Node a)
{
    if (is_constant(a))
        return number(std::asin(std::clamp(value_of(a), -1.f, 1.f)));
    if (m_target == Target::Card)
        return op(Op::ArcSine, Kind::Float, smaller(larger(a, number(-1.f)), number(1.f)));
    return subtract(number(pi / 2), arc_cosine(a));
}

Node Graph::scatter(Node bits)
{
    bits = differ(bits, shift_right(bits, 16));
    bits = int_multiply(bits, whole(s32(0x7feb352du)));
    bits = differ(bits, shift_right(bits, 15));
    bits = int_multiply(bits, whole(s32(0x846ca68bu)));
    return differ(bits, shift_right(bits, 16));
}

Node Graph::unit(const Node bits)
{
    return subtract(as_float(either(shift_right(bits, 9), whole(0x3f800000))), number(1.f));
}

Node Graph::call(const u32 function, const std::span<const Node> arguments, const bool impure)
{
    if (is_constant(arguments.front()) && !truth_of(arguments.front()))
        return no_node;
    // The same question asked twice is one, unless its asking does something.
    if (!impure)
        for (Node i = 0; i < m_codes.size(); ++i)
        {
            const Code& code = m_codes[i];
            if (code.op == Op::Call && code.c == function && std::ranges::equal(arguments_of(code), arguments))
                return i;
        }
    const u32 first = u32(m_arguments.size());
    m_arguments.insert(m_arguments.end(), arguments.begin(), arguments.end());
    m_codes.push_back({Op::Call, Kind::Int, Rate::Lane, impure, first, u32(arguments.size()), function});
    return Node(m_codes.size() - 1);
}

Node Graph::answer(const Node call, const u32 which, const Kind kind)
{
    return put({Op::Answer, kind, Rate::Lane, false, call, which, 0});
}

void Graph::copy(const Graph& from, const std::span<Node* const> nodes, std::vector<Node>& known)
{
    known.resize(from.m_codes.size(), no_node);
    std::vector<bool> needed(from.m_codes.size());
    for (const Node* const node : nodes)
        if (*node != no_node)
            needed[*node] = true;
    const auto need = [&](const Node node) {
        if (known[node] == no_node)
            needed[node] = true;
    };
    for (Node node = Node(needed.size()); node--;)
    {
        if (!needed[node] || known[node] != no_node)
            continue;
        const Code& code = from[node];
        const u32 operands = operands_of(code.op);
        if (operands > 0)
            need(code.a);
        if (operands > 1)
            need(code.b);
        if (operands > 2)
            need(code.c);
        if (code.op == Op::Answer)
            need(code.a);
        if (code.op == Op::Call)
            for (const Node argument : from.arguments_of(code))
                need(argument);
    }
    std::vector<Node> arguments;
    for (Node node = 0; node < needed.size(); ++node)
    {
        if (!needed[node] || known[node] != no_node)
            continue;
        const Code& code = from[node];
        const u32 operands = operands_of(code.op);
        if (code.op == Op::Call)
        {
            arguments.clear();
            for (const Node argument : from.arguments_of(code))
                arguments.push_back(known[argument]);
            known[node] = call(code.c, arguments, code.impure);
        }
        else if (code.op == Op::Answer)
            known[node] = answer(known[code.a], code.b, code.kind);
        else if (!operands)
            known[node] = put(code);
        else if (code.op == Op::ShiftLeft)
            known[node] = shift_left(known[code.a], code.b);
        else if (code.op == Op::ShiftRight)
            known[node] = shift_right(known[code.a], code.b);
        else if (code.op == Op::ShiftRightSigned)
            known[node] = shift_right_signed(known[code.a], code.b);
        // What one of the two places knows by itself is worked out at the other.
        else if (code.op == Op::Sine)
            known[node] = sine(known[code.a]);
        else if (code.op == Op::Cosine)
            known[node] = cosine(known[code.a]);
        else if (code.op == Op::Power2)
            known[node] = power2(known[code.a]);
        else if (code.op == Op::Logarithm2)
            known[node] = logarithm2(known[code.a]);
        else if (code.op == Op::ArcSine)
            known[node] = arc_sine(known[code.a]);
        else if (code.op == Op::ArcCosine)
            known[node] = arc_cosine(known[code.a]);
        else if (code.op == Op::ArcTangent2)
            known[node] = arc_tangent2(known[code.a], known[code.b]);
        else if (operands == 1)
            known[node] = op(code.op, code.kind, known[code.a]);
        else
            known[node] = op(code.op, code.kind, known[code.a], known[code.b], operands > 2 ? known[code.c] : no_node);
    }
    for (Node* const node : nodes)
        if (*node != no_node)
            *node = known[*node];
}
} // namespace effects
