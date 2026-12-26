// Copyright (c) 2026 Grizzly
// Released under the MIT licence, see License.txt
#include "stdafx.h"
#include "Builtins.h"

#include <algorithm>
#include <format>
#include <numbers>

namespace effects
{
using Values = std::vector<Value>;

struct Builtins
{
        // Every value a float, one number going with every part of the widest.
    static Values alike(Script& s, const Values& given, const Place place)
    {
        u8 width = 1;
        for (const Value& value : given)
            width = std::max(width, value.type.width);
        Values made;
        for (const Value& value : given)
            made.push_back(s.need(value, {Kind::Float, width}, place, "a function"));
        return made;
    }

    template <typename Make>
    static Value each(Script& s, const Values& given, const Place place, Make&& make)
    {
        const Values alike_all = alike(s, given, place);
        Value made;
        made.type = alike_all[0].type;
        for (u32 i = 0; i < made.type.width; ++i)
            made.parts[i] = make(s.g, alike_all, i);
        return made;
    }

    static Node dot(Graph& g, const Value& a, const Value& b)
    {
        Node sum = g.multiply(a.parts[0], b.parts[0]);
        for (u32 i = 1; i < a.type.width; ++i)
            sum = g.add(sum, g.multiply(a.parts[i], b.parts[i]));
        return sum;
    }

    static Node between(Graph& g, const Node x, const Node least, const Node most) { return g.smaller(g.larger(x, least), most); }

    static Value cast(Script& s, const Values& given, const Type type, const Place place)
    {
        if (given.size() == 1 && type.kind == Kind::Int && given[0].type.kind == Kind::Float)
            return s.of(s.g.to_int(s.need(given[0], types::number, place, "int").parts[0]), Kind::Int);
        if (given.size() == 1 && type.kind != Kind::Truth && given[0].type.kind == Kind::Truth)
            return s.of(type.kind == Kind::Int ? s.g.choose(given[0].parts[0], s.g.whole(1), s.g.whole(0))
                                               : s.g.choose(given[0].parts[0], s.g.number(1), s.g.number(0)),
                type.kind);
        if (given.size() == 1 && type.kind == Kind::Truth && given[0].type.kind != Kind::Truth)
            return s.binary("!=", given[0], s.number(0), place);
        // More parts than are asked for are left out, as in vec3(color).
        if (given.size() == 1 && given[0].type.width > type.width && given[0].type.kind == type.kind)
        {
            Value made = given[0];
            made.type = type;
            for (u32 i = type.width; i < 4; ++i)
                made.parts[i] = no_node;
            return made;
        }
        if (given.size() == 1)
            return s.need(given[0], type, place, name_of(type));
        Value made;
        u32 width = 0;
        for (const Value& value : given)
            for (u32 i = 0; i < value.type.width; ++i)
            {
                if (width == type.width || value.type.kind == Kind::Truth)
                    s.wrong(place, std::format("{} is not made of these", name_of(type)));
                made.parts[width++] = value.type.kind == Kind::Int && type.kind == Kind::Float ? s.g.to_float(value.parts[i]) : value.parts[i];
            }
        made.type = {type.kind, u8(width)};
        return s.need(made, type, place, name_of(type));
    }

    template <u8 width, Kind kind>
    static Value made_of(Script& s, const Values& v, const Place place)
    {
        return cast(s, v, {kind, width}, place);
    }

    template <Node (Graph::*function)(Node)>
    static Value unary(Script& s, const Values& v, const Place place)
    {
        return each(s, v, place, [](Graph& g, const Values& a, const u32 i) { return (g.*function)(a[0].parts[i]); });
    }
    template <Node (Graph::*function)(Node, Node)>
    static Value both(Script& s, const Values& v, const Place place)
    {
        if (v[0].type.kind == Kind::Int && v[1].type.kind == Kind::Int)
        {
            if constexpr (function == &Graph::smaller)
                return s.of(s.g.int_smaller(v[0].parts[0], v[1].parts[0]), Kind::Int);
            else if constexpr (function == &Graph::larger)
                return s.of(s.g.int_larger(v[0].parts[0], v[1].parts[0]), Kind::Int);
        }
        return each(s, v, place, [](Graph& g, const Values& a, const u32 i) { return (g.*function)(a[0].parts[i], a[1].parts[i]); });
    }

    static Value random(Script& s, const Values& v, const Place place)
    {
        if (v.empty())
            return s.draw(s.number(0), s.number(1), false, 0, place);
        if (v.size() == 1)
            return s.draw(s.of(s.g.number(0), Kind::Float), s.need(v[0], types::number, place, "random"), false, 0, place);
        const Values range = alike(s, v, place);
        return s.draw(range[0], range[1], false, 0, place);
    }
    // fixed_random(channel, least, most): the same for a particle wherever and whenever it is asked.
    static Value fixed_random(Script& s, const Values& v, const Place place)
    {
        const Node channel = s.need(v[0], types::whole, place, "fixed_random").parts[0];
        if (!s.g.is_constant(channel))
            s.wrong(place, "the channel of 'fixed_random' is a plain number");
        if (v.size() == 1)
            return s.draw(s.number(0), s.number(1), true, u32(s.g.whole_of(channel)), place);
        if (v.size() == 2)
            s.wrong(place, "'fixed_random' takes a channel, the least and the most");
        const Values range = alike(s, {v[1], v[2]}, place);
        return s.draw(range[0], range[1], true, u32(s.g.whole_of(channel)), place);
    }
    // From the least to the most, both among them.
    static Value random_int(Script& s, const Values& v, const Place place)
    {
        const Node least = s.need(v[0], types::whole, place, "random_int").parts[0], most = s.need(v[1], types::whole, place, "random_int").parts[0];
        Graph& g = s.g;
        const Node count = g.to_float(g.int_add(g.int_subtract(most, least), g.whole(1)));
        const Node drawn = s.draw(s.number(0), s.of(count, Kind::Float), false, 0, place).parts[0];
        return s.of(g.int_smaller(g.int_add(least, g.to_int(drawn)), most), Kind::Int);
    }
    static Value hash(Script& s, const Values& v, const Place place)
    {
        // Every number has an odd factor of its own; the sum is scattered once.
        constexpr u32 factors[]{0x8da6b343u, 0xd8163841u, 0xcb1ab31fu, 0x9e3779b1u};
        Graph& g = s.g;
        Node bits = g.whole(0);
        u32 next = 0;
        for (const Value& value : v)
            for (u32 i = 0; i < value.type.width; ++i)
            {
                const Node part = value.type.kind == Kind::Float ? g.as_int(value.parts[i])
                    : value.type.kind == Kind::Int                ? value.parts[i]
                                                                  : (s.wrong(place, "'hash' takes numbers"), no_node);
                bits = g.int_add(bits, g.int_multiply(part, g.whole(s32(factors[next % 4] * (next / 4 * 2 + 1)))));
                ++next;
            }
        bits = g.scatter(bits);
        return s.of(bits, Kind::Int);
    }
    static Value unit(Script& s, const Values& v, const Place place)
    {
        return s.of(s.g.unit(s.need(v[0], types::whole, place, "unit").parts[0]), Kind::Float);
    }

    static Value normalize(Script& s, const Values& v, const Place place)
    {
        const Value a = alike(s, v, place)[0];
        Graph& g = s.g;
        const Node size = g.root(g.larger(dot(g, a, a), g.number(1e-20f)));
        const Node scale = g.divide(g.number(1), size);
        Value made = a;
        for (u32 i = 0; i < a.type.width; ++i)
            made.parts[i] = g.multiply(a.parts[i], scale);
        return made;
    }

    static Value cross(Script& s, const Values& v, const Place place)
    {
        const Value a = s.need(v[0], types::vec3, place, "cross"), b = s.need(v[1], types::vec3, place, "cross");
        Graph& g = s.g;
        Value made = a;
        for (u32 i = 0; i < 3; ++i)
        {
            const u32 j = (i + 1) % 3, k = (i + 2) % 3;
            made.parts[i] = g.subtract(g.multiply(a.parts[j], b.parts[k]), g.multiply(a.parts[k], b.parts[j]));
        }
        return made;
    }

    static Value whole_bits(Script& s, const Values& v, const Place place, Node (Graph::*function)(Node, Node))
    {
        return s.of((s.g.*function)(s.need(v[0], types::whole, place, "a function of bits").parts[0],
                        s.need(v[1], types::whole, place, "a function of bits").parts[0]),
            Kind::Int);
    }

    static const Builtin all[];
};

#define EACH(expression) \
    [](Script& s, const Values& v, const Place place) { \
        return Builtins::each(s, v, place, [](Graph& g, const Values& a, const u32 i) { \
            const Node x = a[0].parts[i]; \
            return expression; \
        }); \
    }
#define SECOND a[1].parts[i]
#define THIRD a[2].parts[i]

const Builtin Builtins::all[]{
    {"float", 1, 1, made_of<1, Kind::Float>},
    {"vec2", 1, 2, made_of<2, Kind::Float>},
    {"vec3", 1, 3, made_of<3, Kind::Float>},
    {"vec4", 1, 4, made_of<4, Kind::Float>},
    {"color", 1, 4, made_of<4, Kind::Float>},
    {"quat", 1, 4, made_of<4, Kind::Float>},
    {"int", 1, 1, made_of<1, Kind::Int>},
    {"bool", 1, 1, made_of<1, Kind::Truth>},

    {"abs", 1, 1, unary<&Graph::positive>},
    {"floor", 1, 1, unary<&Graph::floor>},
    {"sqrt", 1, 1, EACH(g.root(g.larger(x, g.number(0))))},
    {"sin", 1, 1, unary<&Graph::sine>},
    {"cos", 1, 1, unary<&Graph::cosine>},
    {"asin", 1, 1, unary<&Graph::arc_sine>},
    {"acos", 1, 1, unary<&Graph::arc_cosine>},
    {"exp2", 1, 1, unary<&Graph::power2>},
    {"log2", 1, 1, unary<&Graph::logarithm2>},
    {"ceil", 1, 1, EACH(g.minus(g.floor(g.minus(x))))},
    {"round", 1, 1, EACH(g.floor(g.add(x, g.number(0.5f))))},
    {"frac", 1, 1, EACH(g.subtract(x, g.floor(x)))},
    {"sign", 1, 1, EACH(g.choose(g.less(x, g.number(0)), g.number(-1), g.choose(g.less(g.number(0), x), g.number(1), g.number(0))))},
    {"saturate", 1, 1, EACH(between(g, x, g.number(0), g.number(1)))},
    {"exp", 1, 1, EACH(g.power2(g.multiply(x, g.number(1.44269504f))))},
    {"log", 1, 1, EACH(g.multiply(g.logarithm2(x), g.number(0.693147181f)))},
    {"tan", 1, 1, EACH(g.divide(g.sine(x), g.cosine(x)))},
    {"atan", 1, 1, EACH(g.arc_tangent2(x, g.number(1)))},
    {"radians", 1, 1, EACH(g.multiply(x, g.number(std::numbers::pi_v<float> / 180)))},
    {"degrees", 1, 1, EACH(g.multiply(x, g.number(180 / std::numbers::pi_v<float>)))},

    {"min", 2, 2, both<&Graph::smaller>},
    {"max", 2, 2, both<&Graph::larger>},
    {"atan2", 2, 2, both<&Graph::arc_tangent2>},
    {"pow", 2, 2, EACH(g.power(g.larger(x, g.number(0)), SECOND))},
    {"step", 2, 2, EACH(g.choose(g.less_equal(x, SECOND), g.number(1), g.number(0)))},
    {"clamp", 3, 3, EACH(between(g, x, SECOND, THIRD))},
    {"lerp", 3, 3, EACH(g.add(x, g.multiply(g.subtract(SECOND, x), THIRD)))},
    {"smoothstep", 3, 3,
        [](Script& s, const Values& v, const Place place) {
            return each(s, v, place, [](Graph& g, const Values& a, const u32 i) {
                const Node least = a[0].parts[i], most = a[1].parts[i];
                const Node t = between(g, g.divide(g.subtract(a[2].parts[i], least), g.subtract(most, least)), g.number(0), g.number(1));
                return g.multiply(g.multiply(t, t), g.subtract(g.number(3), g.multiply(g.number(2), t)));
            });
        }},

    {"dot", 2, 2, [](Script& s, const Values& v, const Place place) {
         const Values a = alike(s, v, place);
         return s.of(dot(s.g, a[0], a[1]), Kind::Float);
     }},
    {"length", 1, 1, [](Script& s, const Values& v, const Place place) {
         const Value a = alike(s, v, place)[0];
         return s.of(s.g.root(dot(s.g, a, a)), Kind::Float);
     }},
    {"distance", 2, 2, [](Script& s, const Values& v, const Place place) {
         const Value between_them = s.binary("-", v[0], v[1], place);
         return s.of(s.g.root(dot(s.g, between_them, between_them)), Kind::Float);
     }},
    {"normalize", 1, 1, normalize},
    {"cross", 2, 2, cross},

    {"random", 0, 2, random},
    {"random_int", 2, 2, random_int},
    {"fixed_random", 1, 3, fixed_random},
    {"hash", 1, 4, hash},
    {"unit", 1, 1, unit},
    // Of an int: `count` bits from the one of number `first` on, as a number from 0 to 1 with 1 left out.
    {"bits", 3, 3, [](Script& s, const Values& v, const Place place) {
         Graph& g = s.g;
         const Node from = s.need(v[0], types::whole, place, "bits").parts[0];
         const Node first = s.need(v[1], types::whole, place, "bits").parts[0], count = s.need(v[2], types::whole, place, "bits").parts[0];
         if (!g.is_constant(first) || !g.is_constant(count) || u32(g.whole_of(first)) > 31 || g.whole_of(count) < 1 || g.whole_of(count) > 24)
             s.wrong(place, "'bits' takes an int and two plain numbers");
         const u32 states = 1u << g.whole_of(count);
         const Node part = g.both(g.shift_right(from, u32(g.whole_of(first))), g.whole(s32(states - 1)));
         return s.of(g.multiply(g.to_float(part), g.number(1.f / float(states))), Kind::Float);
     }},
    {"bit_and", 2, 2, [](Script& s, const Values& v, const Place place) { return whole_bits(s, v, place, &Graph::both); }},
    {"bit_or", 2, 2, [](Script& s, const Values& v, const Place place) { return whole_bits(s, v, place, &Graph::either); }},
    {"bit_xor", 2, 2, [](Script& s, const Values& v, const Place place) { return whole_bits(s, v, place, &Graph::differ); }},
};

#undef EACH
#undef SECOND
#undef THIRD

const Builtin* find_builtin(const std::string_view name)
{
    const auto found = std::ranges::find(Builtins::all, name, &Builtin::name);
    return found == std::end(Builtins::all) ? nullptr : &*found;
}
} // namespace effects
