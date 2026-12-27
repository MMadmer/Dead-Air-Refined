// Copyright (c) 2026 Grizzly
// Released under the MIT licence, see License.txt
#include "stdafx.h"
#include "Script.h"
#include "Builtins.h"

#include "Samples.h"
#include "xrEffects/Program/Functions.h"
#include "xrEffects/Program/Tables.h"
#include "xrEffects/Program/World.h"

#include <algorithm>
#include <cmath>
#include <format>
#include <utility>

namespace effects
{
namespace
{
constexpr u32 deepest_call = 48; // calls within calls
constexpr u32 most_turns = 64;
constexpr u32 most_done = 1u << 17; // statements of a stage, those of all it calls and of every turn of a loop
constexpr std::string_view letters[]{"xyzw", "rgba"};

std::vector<std::string_view> parts_of(std::string_view name)
{
    std::vector<std::string_view> parts;
    for (size_t point; (point = name.find('.')) != name.npos; name.remove_prefix(point + 1))
        parts.push_back(name.substr(0, point));
    parts.push_back(name);
    return parts;
}

// Which part of a vector a letter means; four for none.
u32 part_of(const char letter)
{
    for (const std::string_view set : letters)
        if (const size_t at = set.find(letter); at != set.npos)
            return u32(at);
    return 4;
}

struct Deeper
{
    u32& depth;
    explicit Deeper(u32& of) : depth(of) { ++depth; }
    ~Deeper() { --depth; }
};
} // namespace

// What a function or a module knows, for as long as it runs.
class Script::Open
{
    std::deque<Frame>& m_frames;

public:
    Open(std::deque<Frame>& frames, Frame frame) : m_frames(frames) { m_frames.push_back(std::move(frame)); }
    ~Open() { m_frames.pop_back(); }
};

// A value begun inside of braces ends with them, and the one outside that had its name is there again.
class Script::Braces
{
    Frame& m_frame;

public:
    explicit Braces(Frame& frame) : m_frame(frame) { m_frame.begun.emplace_back(); }
    ~Braces()
    {
        for (auto& [name, outside] : m_frame.begun.back())
            if (outside)
                m_frame.locals.insert_or_assign(name, std::move(*outside));
            else
                m_frame.locals.erase(name);
        m_frame.begun.pop_back();
    }
};

Script::Script(Graph& graph, const Library& library, std::vector<Problem>& problems, Surroundings around, std::string file)
    : g(graph), m_library(library), m_problems(problems), m_around(std::move(around)), m_asked(graph.truth(true)), m_alive(graph.truth(true))
{
    m_frames.push_back({.file = std::move(file)});
}

void Script::report(const Place place, std::string text)
{
    Problem problem{place.file ? *place.file : m_frames.back().file, place, std::move(text)};
    // One mistake is met once for every stage and every round it is looked at in.
    if (std::ranges::none_of(m_problems, [&](const Problem& known) {
            return known.file == problem.file && known.place.line == place.line && known.place.column == place.column && known.text == problem.text;
        }))
        m_problems.push_back(std::move(problem));
}

void Script::wrong(const Place place, std::string text)
{
    report(place, std::move(text));
    throw Lost{};
}

void Script::endless(const Place place, std::string text)
{
    if (!std::exchange(m_is_endless, true))
        report(place, std::move(text));
    throw Endless{};
}

void Script::begin_value(const std::string& name, Value value)
{
    Frame& frame = m_frames.back();
    if (!frame.begun.empty())
    {
        const auto known = frame.locals.find(name);
        frame.begun.back().try_emplace(name, known == frame.locals.end() ? std::nullopt : std::optional(known->second));
    }
    frame.locals.insert_or_assign(name, std::move(value));
}

// ------------------------------------------------------------------------------------------------------------- Values

Value Script::number(const float value) const { return {types::number, {g.number(value), no_node, no_node, no_node}}; }
Value Script::whole(const s32 value) const { return {types::whole, {g.whole(value), no_node, no_node, no_node}}; }
Value Script::truth(const bool value) const { return {types::truth, {g.truth(value), no_node, no_node, no_node}}; }
Value Script::of(const Node node, const Kind kind) const { return {{kind, 1}, {node, no_node, no_node, no_node}}; }

bool Script::is_whole(const Node node) const
{
    if (g[node].kind != Kind::Float || !g.is_constant(node))
        return false;
    const float number = g.value_of(node);
    return std::abs(number) < 1e9f && std::floor(number) == number;
}

std::optional<Value> Script::converted(const Value& value, const Type type) const
{
    if (value.is_symbol() || value.is_record())
        return {};
    if (value.type == type)
        return value;
    Value made;
    made.type = type;
    const u32 given = value.type.width;
    // One number for all parts, or a colour that is not see-through out of three.
    const bool is_colour = type.width == 4 && given == 3 && type.kind == Kind::Float;
    if (given != type.width && given != 1 && !is_colour)
        return {};
    for (u32 i = 0; i < type.width; ++i)
    {
        if (i >= given && given != 1)
        {
            made.parts[i] = g.number(1);
            continue;
        }
        const Node from = value.parts[given == 1 ? 0 : i];
        if (type.kind == value.type.kind)
            made.parts[i] = from;
        else if (type.kind == Kind::Float && value.type.kind == Kind::Int)
            made.parts[i] = g.to_float(from);
        // 2 is a whole number where one is needed.
        else if (type.kind == Kind::Int && is_whole(from))
            made.parts[i] = g.to_int(from);
        else if (type.kind == Kind::Int && value.type.kind == Kind::Float && g.is_constant(from) && std::floor(g.value_of(from)) == g.value_of(from) &&
            std::abs(g.value_of(from)) < 2147483648.f)
            made.parts[i] = g.whole(s32(g.value_of(from)));
        else
            return {};
    }
    return made;
}

Type Script::common(const Value& a, const Value& b) const
{
    if (a.type == b.type)
        return a.type;
    // A 2 beside a whole number is one.
    const auto fits = [&](const Value& v) {
        return v.type.kind == Kind::Int || std::all_of(v.parts.begin(), v.parts.begin() + v.type.width, [&](const Node part) { return is_whole(part); });
    };
    const bool whole = (a.type.kind == Kind::Int || b.type.kind == Kind::Int) && fits(a) && fits(b);
    return {a.type.kind == b.type.kind ? a.type.kind : whole ? Kind::Int : Kind::Float, std::max(a.type.width, b.type.width)};
}

Value Script::need(const Value& value, const Type type, const Place place, const std::string_view what)
{
    if (auto made = converted(value, type))
        return *made;
    if (value.is_symbol())
        wrong(place, std::format("{}: '{}' is not known here", what, value.symbol));
    if (value.is_record())
        wrong(place, std::format("{}: one of the answer's values has to be named, as in answer.{}", what, value.fields.front().name));
    wrong(place, std::format("{}: {} is needed, this is {}", what, name_of(type), name_of(value.type)));
}

bool Script::same(const Value& a, const Value& b)
{
    return a.type == b.type && a.symbol == b.symbol && std::ranges::equal(a.parts, b.parts) &&
        std::ranges::equal(a.fields, b.fields, [](const auto& x, const auto& y) { return x.name == y.name && same(x.value, y.value); });
}

Value Script::choose(const Node condition, const Value& yes, const Value& no) const
{
    if (same(yes, no))
        return yes;
    Value made = yes;
    for (u32 i = 0; i < yes.type.width; ++i)
        made.parts[i] = g.choose(condition, yes.parts[i], no.parts[i]);
    for (size_t i = 0; i < made.fields.size(); ++i)
        made.fields[i].value = choose(condition, yes.fields[i].value, no.fields[i].value);
    return made;
}

Value Script::lerp(const Value& a, const Value& b, const Node t) const
{
    Value made = a;
    for (u32 i = 0; i < a.type.width; ++i)
        made.parts[i] = g.add(a.parts[i], g.multiply(g.subtract(b.parts[i], a.parts[i]), t));
    return made;
}

Value Script::binary(const std::string_view sign, Value a, Value b, const Place place)
{
    const bool equals = sign == "==" || sign == "!=";
    if (a.is_symbol() || b.is_symbol())
    {
        if (a.is_symbol() && b.is_symbol() && equals)
            return truth((a.symbol == b.symbol) == (sign == "=="));
        wrong(place, std::format("'{}' is not known here", a.is_symbol() ? a.symbol : b.symbol));
    }
    if (a.is_record() || b.is_record())
        wrong(place, "one of the answer's values has to be named");

    if (sign == "&&" || sign == "||")
    {
        const Node left = need(a, types::truth, place, sign).parts[0], right = need(b, types::truth, place, sign).parts[0];
        return of(sign == "&&" ? g.both(left, right) : g.either(left, right), Kind::Truth);
    }

    // Both as one type: whole numbers stay whole among themselves, and one number goes with every part of a vector.
    if (a.type.kind == Kind::Truth || b.type.kind == Kind::Truth)
    {
        if (a.type != b.type || !equals)
            wrong(place, std::format("'{}' takes no yes or no", sign));
        const Node differ = g.differ(a.parts[0], b.parts[0]);
        return of(sign == "!=" ? differ : g.opposite(differ), Kind::Truth);
    }
    const auto as_whole = [&](const Value& v) {
        return v.type.kind == Kind::Int || std::all_of(v.parts.begin(), v.parts.begin() + v.type.width, [&](const Node part) { return is_whole(part); });
    };
    const bool whole = (a.type.kind == Kind::Int || b.type.kind == Kind::Int) && as_whole(a) && as_whole(b) && sign != "/";
    const u8 width = std::max(a.type.width, b.type.width);
    if ((a.type.width != width && a.type.width != 1) || (b.type.width != width && b.type.width != 1))
        wrong(place, std::format("'{}' of {} and {}", sign, name_of(a.type), name_of(b.type)));
    const Type type{whole ? Kind::Int : Kind::Float, width};
    a = need(a, type, place, sign);
    b = need(b, type, place, sign);

    const auto each = [&](const Kind kind, auto&& make) {
        Value made;
        made.type = {kind, width};
        for (u32 i = 0; i < width; ++i)
            made.parts[i] = make(a.parts[i], b.parts[i]);
        return made;
    };
    if (sign == "+")
        return each(type.kind, [&](const Node x, const Node y) { return whole ? g.int_add(x, y) : g.add(x, y); });
    if (sign == "-")
        return each(type.kind, [&](const Node x, const Node y) { return whole ? g.int_subtract(x, y) : g.subtract(x, y); });
    if (sign == "*")
        return each(type.kind, [&](const Node x, const Node y) { return whole ? g.int_multiply(x, y) : g.multiply(x, y); });
    if (sign == "/")
        return each(type.kind, [&](const Node x, const Node y) { return g.divide(x, y); });
    if (sign == "%")
        return each(type.kind, [&](const Node x, const Node y) {
            // The sign of the divisor, as a place in something that repeats.
            return whole ? g.int_remainder(x, y) : g.subtract(x, g.multiply(g.floor(g.divide(x, y)), y));
        });

    if (width != 1 && !equals)
        wrong(place, std::format("'{}' compares single numbers, not {}", sign, name_of(type)));
    const auto less = [&](const Node x, const Node y) { return whole ? g.int_less(x, y) : g.less(x, y); };
    const auto less_equal = [&](const Node x, const Node y) { return whole ? g.opposite(g.int_less(y, x)) : g.less_equal(x, y); };
    const Node x = a.parts[0], y = b.parts[0];
    if (sign == "<")
        return of(less(x, y), Kind::Truth);
    if (sign == "<=")
        return of(less_equal(x, y), Kind::Truth);
    if (sign == ">")
        return of(less(y, x), Kind::Truth);
    if (sign == ">=")
        return of(less_equal(y, x), Kind::Truth);
    Node all = g.truth(true);
    for (u32 i = 0; i < width; ++i)
        all = g.both(all, whole ? g.int_equal(a.parts[i], b.parts[i]) : g.equal(a.parts[i], b.parts[i]));
    return of(sign == "==" ? all : g.opposite(all), Kind::Truth);
}

// -------------------------------------------------------------------------------------------------------------- Names

std::optional<Value> Script::read(const std::string& full_name)
{
    if (const auto now = m_now.find(full_name); now != m_now.end())
        return now->second;
    auto first = m_around.first(full_name);
    if (first)
    {
        m_first.emplace(full_name, *first);
        m_now.emplace(full_name, *first);
    }
    return first;
}

void Script::write(const std::string& full_name, Value value)
{
    read(full_name);
    m_now.insert_or_assign(full_name, std::move(value));
}

std::vector<std::string> Script::written() const
{
    std::vector<std::string> names;
    for (const auto& [name, value] : m_now)
        if (const auto first = m_first.find(name); first == m_first.end() || !same(first->second, value))
            names.push_back(name);
    return names;
}

namespace
{
// How many parts of a name are the name itself; what follows are parts of its value.
size_t own_parts(const std::vector<std::string_view>& parts)
{
    return parts.size() > 2 && (parts[1] == "initial" || parts[1] == "previous" || parts[1] == "poured") ? 3 : 2;
}

std::string joined(const std::vector<std::string_view>& parts, const size_t from, const size_t to)
{
    std::string made;
    for (size_t i = from; i < std::min(to, parts.size()); ++i)
        made += (made.empty() ? "" : ".") + std::string(parts[i]);
    return made;
}
} // namespace

Value Script::member(const Value& value, const std::string_view name, const Place place)
{
    if (value.is_record())
    {
        for (const auto& [field, held] : value.fields)
            if (field == name)
                return held;
        std::string known;
        for (const auto& [field, held] : value.fields)
            known += (known.empty() ? "" : ", ") + field;
        wrong(place, std::format("the answer has no '{}', it has {}", name, known));
    }
    if (value.is_symbol())
        wrong(place, std::format("'{}' is not known here", value.symbol));
    if (name.size() > 4)
        wrong(place, std::format("{} has no '{}'", name_of(value.type), name));
    Value made;
    made.type = {value.type.kind, u8(name.size())};
    for (size_t i = 0; i < name.size(); ++i)
    {
        const u32 part = part_of(name[i]);
        if (part >= value.type.width)
            wrong(place, std::format("{} has no '{}'", name_of(value.type), name));
        made.parts[i] = value.parts[part];
    }
    return made;
}

Value Script::name(const Expression& expression)
{
    // Whether nothing has killed it so far.
    if (expression.text == "particle.alive")
        return of(m_alive, Kind::Truth);
    const auto parts = parts_of(expression.text);
    size_t taken = 1;
    std::optional<Value> found;
    if (const auto local = m_frames.back().locals.find(parts[0]); local != m_frames.back().locals.end())
        found = local->second;
    else if (m_around.spaces.contains(parts[0]) && parts.size() > 1)
    {
        taken = own_parts(parts);
        found = read(m_around.full(joined(parts, 0, taken)));
        if (!found)
            wrong(expression.place, std::format("'{}' has no value yet", joined(parts, 0, taken)));
    }
    else if (parts.size() == 1)
    {
        Value symbol;
        symbol.symbol = expression.text;
        return symbol;
    }
    else
        wrong(expression.place, std::format("'{}' is not known here", parts[0]));
    for (size_t i = taken; i < parts.size(); ++i)
        found = member(*found, parts[i], expression.place);
    return *found;
}

// -------------------------------------------------------------------------------------------------------- Expressions

Value Script::literal(const Expression& expression)
{
    Value made;
    made.symbol = expression.text;
    return made;
}

std::optional<Value> Script::value_or_problem(const Expression& expression)
{
    try
    {
        return value(expression);
    }
    catch (const Lost&)
    {
        return {};
    }
    catch (const Endless&)
    {
        return {};
    }
}

Value Script::value(const Expression& expression)
{
    using Is = Expression::Kind;
    const auto argument = [&](const size_t i) -> const Expression& { return *expression.arguments[i].value; };
    switch (expression.kind)
    {
    case Is::Number: return number(float(expression.number));
    case Is::Truth: return truth(expression.number != 0);
    case Is::Text: return literal(expression);
    case Is::Name: return name(expression);
    case Is::Vector:
    {
        // Of numbers and of vectors, one after another.
        Value made;
        u32 width = 0;
        for (const Argument& part : expression.arguments)
        {
            const Value given = value(*part.value);
            if (given.is_symbol() || given.is_record() || given.type.kind == Kind::Truth || width + given.type.width > 4)
                wrong(part.value->place, "a vector is made of two to four numbers");
            for (u32 i = 0; i < given.type.width; ++i)
                made.parts[width++] = given.type.kind == Kind::Int ? g.to_float(given.parts[i]) : given.parts[i];
        }
        made.type = {Kind::Float, u8(width)};
        return made;
    }
    case Is::Unary:
    {
        const Value of_what = value(argument(0));
        if (expression.text == "!")
            return of(g.opposite(need(of_what, types::truth, expression.place, "'!'").parts[0]), Kind::Truth);
        if (of_what.is_symbol() || of_what.is_record() || of_what.type.kind == Kind::Truth)
            wrong(expression.place, "'-' takes a number");
        Value made = of_what;
        for (u32 i = 0; i < made.type.width; ++i)
            made.parts[i] = made.type.kind == Kind::Int ? g.int_subtract(g.whole(0), made.parts[i]) : g.minus(made.parts[i]);
        return made;
    }
    case Is::Binary:
    {
        Value left = value(argument(0)), right = value(argument(1));
        // Beside a symbol a bare name is one too, though a value has the same name: `align == velocity`.
        const auto beside = [&](const Value& known, const Expression& other, Value& its) {
            if (known.is_symbol() && !its.is_symbol() && other.kind == Is::Name && !other.text.contains('.'))
            {
                its = {};
                its.symbol = other.text;
            }
        };
        if (expression.text == "==" || expression.text == "!=")
            beside(left, argument(1), right), beside(right, argument(0), left);
        return binary(expression.text, left, right, expression.place);
    }
    case Is::Choice:
    {
        const Node condition = need(value(argument(0)), types::truth, expression.place, "'?'").parts[0];
        if (g.is_constant(condition))
            return value(argument(g.truth_of(condition) ? 1 : 2));
        Value yes = value(argument(1)), no = value(argument(2));
        if (yes.is_record() || no.is_record() || yes.is_symbol() || no.is_symbol())
            wrong(expression.place, "'?' chooses between numbers");
        const Type type = common(yes, no);
        yes = need(yes, type, argument(1).place, "'?'");
        no = need(no, type, argument(2).place, "'?'");
        return choose(condition, yes, no);
    }
    case Is::Call: return call(expression);
    case Is::Member: return member(value(argument(0)), expression.text, expression.place);
    case Is::Curve: return curve(expression);
    }
    return {};
}

bool Script::has_written(const std::string_view name) const
{
    const auto now = m_now.find(name);
    const auto first = m_first.find(name);
    return now != m_now.end() && (first == m_first.end() || !same(first->second, now->second));
}

Value Script::call(const Expression& expression)
{
    const Deeper deeper(m_depth);
    if (m_depth > deepest_call)
        endless(expression.place, "functions call one another without an end");
    if (expression.text == "play" || expression.text == "sound")
        return play(expression);
    if (expression.text == "beside" || expression.text == "cell_at" || expression.text == "sample" || expression.text == "pour")
        return ask_cells(expression);
    if (expression.text == "picture" || expression.text == "field" || expression.text == "surface")
        return sample(expression);
    // What a module remembers from tick to tick, and what it begins with.
    if (expression.text == "or_else")
    {
        if (expression.arguments.size() != 2 || expression.arguments[0].value->kind != Expression::Kind::Name)
            wrong(expression.place, "'or_else' takes a name and what it begins with");
        const std::string full = m_around.full(expression.arguments[0].value->text);
        if (auto known = read(full))
            return *known;
        const Value beginning = value(*expression.arguments[1].value);
        if (!m_around.begins || !m_around.may_write(full) || beginning.is_symbol() || beginning.is_record() ||
            !std::ranges::all_of(std::span(beginning.parts).first(beginning.type.width), [&](const Node node) { return g.is_constant(node); }))
            wrong(expression.place, std::format("'{}' cannot begin with this", expression.arguments[0].value->text));
        m_around.begins(full, beginning);
        return beginning;
    }
    // Whether a module has had its turn already, and whether something has been written in this stage, for a renderer in any
    // of the emitter's: known while the effect is made.
    if (expression.text == "has_run" || expression.text == "is_written")
    {
        if (expression.arguments.size() != 1 || expression.arguments[0].value->kind != Expression::Kind::Name)
            wrong(expression.place, std::format("'{}' takes a name", expression.text));
        const std::string& of_what = expression.arguments[0].value->text;
        if (expression.text == "has_run")
            return truth(has_called(of_what));
        const std::string full = m_around.full(of_what);
        return truth(has_written(full) || (m_around.written && m_around.written(full)));
    }
    if (const Builtin* const builtin = find_builtin(expression.text))
    {
        std::vector<Value> arguments;
        for (const Argument& argument : expression.arguments)
        {
            if (!argument.name.empty())
                wrong(argument.value->place, std::format("'{}' takes its values by their order", expression.text));
            arguments.push_back(value(*argument.value));
            if (arguments.back().is_symbol() || arguments.back().is_record())
                need(arguments.back(), types::number, argument.value->place, expression.text);
        }
        if (arguments.size() < builtin->least || arguments.size() > builtin->most)
            wrong(expression.place, std::format("'{}' takes {} values{}, not {}", expression.text, builtin->least,
                builtin->most > builtin->least ? std::format(" to {}", builtin->most) : "", arguments.size()));
        return builtin->make(*this, arguments, expression.place);
    }
    if (const Function* const function = m_library.function(expression.text, m_frames.back().file))
        return call_function(*function, expression);
    if (const u32 function = find_world_function(expression.text); function != no_node)
        return ask_world(function, expression);
    wrong(expression.place, std::format("there is no function '{}'", expression.text));
}

Value Script::call_function(const Function& function, const Expression& expression)
{
    Frame frame;
    frame.file = function.file;
    frame.returns = true;
    take_inputs(function.inputs, given_of(expression.arguments), expression.place, function.name, frame);
    const Open open(m_frames, std::move(frame));
    run(function.code);
    const auto returned = std::move(m_frames.back().returned);
    if (!returned)
        wrong(expression.place, std::format("'{}' answers nothing", function.name));
    return *returned;
}

// picture("spot.tga", at) is what a picture has there, its corners at (0, 0) and (1, 1); field("swirl.fga", at) is the
// direction a field has there, and none outside of its box; surface("barrel.ogf", pick) is a place on a model and the way
// out of it there, another one for each number from 0 to 1.
Value Script::sample(const Expression& expression)
{
    const bool is_field = expression.text == "field", is_surface = expression.text == "surface";
    const Value of = expression.arguments.size() == 2 ? value(*expression.arguments[0].value) : Value{};
    if (!of.is_symbol())
        wrong(expression.place, std::format("'{}' takes the name of a file and a {}", expression.text, is_surface ? "number" : "place"));
    std::string name = of.symbol;
    if (is_surface && !name.ends_with(".ogf"))
        name += ".ogf";
    const auto file = m_library.data(name);
    if (!file)
        wrong(expression.place, std::format("there is no file '{}'", name));
    std::string why;
    const auto samples = is_surface ? read_surface(*file, why) : is_field ? read_field(*file, why) : read_picture(*file, why);
    if (!samples)
        wrong(expression.place, std::format("'{}': {}", name, why));
    const auto room = tables::put(samples->numbers);
    if (!room)
        wrong(expression.place, std::string(tables::no_room));
    const u32 first = *room, axes = is_field ? 3 : 2;
    if (is_surface)
    {
        const Node pick = need(value(*expression.arguments[1].value), types::number, expression.place, "a number").parts[0];
        const float count = float(samples->count());
        const Node index = g.to_int(g.smaller(g.larger(g.multiply(pick, g.number(count)), g.number(0)), g.number(count - 1)));
        Value record;
        for (const u32 from : {0u, 3u})
        {
            Value part;
            part.type = types::vec3;
            for (u32 axis = 0; axis < 3; ++axis)
                part.parts[axis] = g.table(g.int_add(index, g.whole(s32(first + (from + axis) * samples->count()))));
            record.fields.emplace_back(from ? "normal" : "position", part);
        }
        return record;
    }
    const Value at = need(value(*expression.arguments[1].value), is_field ? types::vec3 : types::vec2, expression.place, "a place");

    std::array<Node, 3> share{};      // of the way from a sample to the next one
    std::array<Node, 3> before{}, behind{}; // what the two add to the number of the sample
    Node inside = g.truth(true);
    u32 step = 1;
    for (u32 axis = 0; axis < axes; ++axis)
    {
        const u32 size = samples->size[axis];
        const float least = is_field ? samples->least[axis] : 0, greatest = is_field ? samples->greatest[axis] : 1;
        // The samples of a field stand on the sides of its box, those of a picture are in the middle of its points.
        const float pieces = is_field ? float(size - 1) : float(size);
        const Node scaled = g.subtract(g.multiply(g.subtract(at.parts[axis], g.number(least)), g.number(pieces / (greatest - least))), g.number(is_field ? 0.f : 0.5f));
        const Node place = g.smaller(g.larger(scaled, g.number(0)), g.number(float(size - 1)));
        const Node index = g.to_int(place);
        share[axis] = g.subtract(place, g.to_float(index));
        before[axis] = g.int_multiply(index, g.whole(s32(step)));
        behind[axis] = g.int_multiply(g.int_smaller(g.int_add(index, g.whole(1)), g.whole(s32(size - 1))), g.whole(s32(step)));
        if (is_field)
            inside = g.both(inside, g.both(g.less_equal(g.number(least), at.parts[axis]), g.less_equal(at.parts[axis], g.number(greatest))));
        step *= size;
    }
    std::array<Node, 8> corners;
    for (u32 corner = 0; corner < 1u << axes; ++corner)
    {
        corners[corner] = corner & 1 ? behind[0] : before[0];
        for (u32 axis = 1; axis < axes; ++axis)
            corners[corner] = g.int_add(corners[corner], corner >> axis & 1 ? behind[axis] : before[axis]);
    }
    Value made;
    made.type = is_field ? types::vec3 : types::vec4;
    for (u32 part = 0; part < made.type.width; ++part)
    {
        std::array<Node, 8> read;
        for (u32 corner = 0; corner < 1u << axes; ++corner)
            read[corner] = g.table(g.int_add(corners[corner], g.whole(s32(first + part * samples->count()))));
        for (u32 axis = 0, left = 1u << axes; axis < axes; ++axis, left /= 2)
            for (u32 i = 0; i < left / 2; ++i)
                read[i] = g.add(read[i * 2], g.multiply(g.subtract(read[i * 2 + 1], read[i * 2]), share[axis]));
        made.parts[part] = is_field ? g.choose(inside, read[0], g.number(0)) : read[0];
    }
    return made;
}

Value Script::ask_world(const u32 function, const Expression& expression)
{
    const WorldFunction& asked_function = world_function(function);
    if (g.target() == Target::Card && !asked_function.card)
    {
        // What the weather blows is worked out from its numbers there.
        if (const Function* const instead = m_library.function(std::format("{}_on_card", asked_function.name)))
            return call_function(*instead, expression);
        wrong(expression.place, std::format("the video card does not know '{}'", asked_function.name));
    }
    if (function == world_body && (m_around.stage.starts_with("effect.") || m_around.stage.starts_with("emitter.")))
        wrong(expression.place, std::format("'{}' is asked for particles", asked_function.name));
    if (expression.arguments.size() < asked_function.needed || expression.arguments.size() > asked_function.arguments.size())
        wrong(expression.place, std::format("'{}' takes {} values{}, not {}", asked_function.name, asked_function.needed,
            asked_function.arguments.size() > asked_function.needed ? std::format(" to {}", asked_function.arguments.size()) : "", expression.arguments.size()));
    std::vector<Node> arguments{asked()};
    for (size_t i = 0; i < asked_function.arguments.size(); ++i)
    {
        if (i >= expression.arguments.size())
        {
            const auto [kind, width] = asked_function.arguments[i];
            arguments.insert(arguments.end(), width, kind == Kind::Float ? g.number(0) : kind == Kind::Int ? g.whole(0) : g.truth(false));
            continue;
        }
        const Expression& given = *expression.arguments[i].value;
        const auto [kind, width] = asked_function.arguments[i];
        const Value its = value(given);
        if (kind == Kind::Int && its.is_symbol())
        {
            arguments.push_back(g.whole(s32(number_of_kind(its.symbol))));
            continue;
        }
        const Value argument = need(its, {kind, width}, given.place, asked_function.name);
        arguments.insert(arguments.end(), argument.parts.begin(), argument.parts.begin() + width);
    }
    const Node call = g.call(function, arguments, asked_function.impure);
    Value record;
    u32 which = 0;
    for (size_t i = 0; i < asked_function.answers.size(); ++i)
    {
        const auto [kind, width] = asked_function.answers[i];
        Value answer;
        answer.type = {kind, width};
        for (u32 part = 0; part < width; ++part, ++which)
            answer.parts[part] = call != no_node ? g.answer(call, which, kind)
                : kind == Kind::Float            ? g.number(0)
                : kind == Kind::Int              ? g.whole(0)
                                                 : g.truth(false);
        if (asked_function.answers.size() == 1)
            return answer;
        record.fields.emplace_back(std::string(asked_function.answer_names[i]), std::move(answer));
    }
    return record;
}

// ------------------------------------------------------------------------------------------------------------- Curves

namespace
{
struct Key
{
    float at;
    std::array<float, 4> value;
    std::array<float, 4> slope; // of a cubic curve
};

// Slopes that never lead past a key: none at the ends and at the turns.
void smooth(std::vector<Key>& keys, const u32 width)
{
    for (size_t i = 0; i < keys.size(); ++i)
        for (u32 c = 0; c < width; ++c)
        {
            keys[i].slope[c] = 0;
            if (!i || i + 1 == keys.size())
                continue;
            const float before = (keys[i].value[c] - keys[i - 1].value[c]) / (keys[i].at - keys[i - 1].at);
            const float after = (keys[i + 1].value[c] - keys[i].value[c]) / (keys[i + 1].at - keys[i].at);
            if (before * after > 0)
                keys[i].slope[c] = 2 * before * after / (before + after);
        }
}

float read_curve(const std::vector<Key>& keys, const float at, const u32 c, const bool cubic)
{
    if (at <= keys.front().at)
        return keys.front().value[c];
    if (at >= keys.back().at)
        return keys.back().value[c];
    size_t i = 1;
    while (keys[i].at < at)
        ++i;
    const Key &a = keys[i - 1], &b = keys[i];
    const float length = b.at - a.at, t = (at - a.at) / length;
    if (!cubic)
        return a.value[c] + (b.value[c] - a.value[c]) * t;
    const float t2 = t * t, t3 = t2 * t;
    return a.value[c] * (2 * t3 - 3 * t2 + 1) + a.slope[c] * length * (t3 - 2 * t2 + t) + b.value[c] * (3 * t2 - 2 * t3) +
        b.slope[c] * length * (t3 - t2);
}
} // namespace

Value Script::curve(const Expression& expression)
{
    const Node at = need(value(*expression.arguments[0].value), types::number, expression.place, "a curve").parts[0];
    const bool cubic = expression.text == "cubic", step = expression.text == "step";
    if (!cubic && !step && expression.text != "linear")
        wrong(expression.place, std::format("a curve is linear, cubic or step, not '{}'", expression.text));

    std::vector<Value> values;
    Type type = types::number;
    bool constant = true;
    for (size_t i = 0; i < expression.keys.size(); ++i)
    {
        const Expression::Key& key = expression.keys[i];
        if (i && key.at <= expression.keys[i - 1].at)
            wrong(key.value->place, "the keys of a curve stand in their order");
        values.push_back(value(*key.value));
        type.width = std::max(type.width, values.back().type.width);
    }
    std::vector<Key> keys;
    for (size_t i = 0; i < values.size(); ++i)
    {
        values[i] = need(values[i], type, expression.keys[i].value->place, "a key of a curve");
        Key& key = keys.emplace_back();
        key.at = expression.keys[i].at;
        for (u32 c = 0; c < type.width; ++c)
        {
            constant &= g.is_constant(values[i].parts[c]);
            key.value[c] = constant ? g.value_of(values[i].parts[c]) : 0;
        }
    }
    if (values.size() == 1)
        return values[0];
    if (step)
    {
        Value made = values[0];
        for (size_t i = 1; i < values.size(); ++i)
            made = choose(g.less(at, g.number(keys[i].at)), made, values[i]);
        return made;
    }
    if (cubic && !constant)
        wrong(expression.place, "the keys of a cubic curve are plain numbers");

    const auto way = [&](const size_t i) { // from key i - 1 to key i, 0 to 1
        const float scale = 1.f / (keys[i].at - keys[i - 1].at);
        const Node gone = g.multiply(g.subtract(at, g.number(keys[i - 1].at)), g.number(scale));
        return g.smaller(g.larger(gone, g.number(0)), g.number(1));
    };
    const auto climb = [&](Value made, const size_t i, const Node t) {
        for (u32 c = 0; c < type.width; ++c)
            made.parts[c] = g.add(made.parts[c], g.multiply(t, g.subtract(values[i].parts[c], values[i - 1].parts[c])));
        return made;
    };
    if (cubic && keys.size() == 2)
    {
        const Node t = way(1);
        return climb(values[0], 1, g.multiply(g.multiply(t, t), g.subtract(g.number(3), g.multiply(g.number(2), t))));
    }
    if (!cubic && (keys.size() <= 6 || !constant))
    {
        Value made = values[0];
        for (size_t i = 1; i < keys.size(); ++i)
            made = climb(made, i, way(i));
        return made;
    }

    // As many numbers as it takes for a straight line between two of them to pass for the curve.
    if (cubic)
        smooth(keys, type.width);
    const float begin = keys.front().at, length = keys.back().at - begin;
    std::array<float, 4> range{};
    for (u32 c = 0; c < type.width; ++c)
        for (const Key& key : keys)
            range[c] = std::max(range[c], std::abs(key.value[c] - keys[0].value[c]));
    u32 pieces = 8;
    for (; pieces < 256; pieces *= 2)
    {
        bool passes = true;
        for (u32 i = 0; i < pieces * 4 && passes; ++i)
        {
            const float place = float(i) / 4, whole_place = std::floor(place), t = place - whole_place;
            for (u32 c = 0; c < type.width; ++c)
            {
                const float a = read_curve(keys, begin + length * whole_place / float(pieces), c, cubic);
                const float b = read_curve(keys, begin + length * (whole_place + 1) / float(pieces), c, cubic);
                passes &= std::abs(a + (b - a) * t - read_curve(keys, begin + length * place / float(pieces), c, cubic)) <= range[c] * 0.004f;
            }
        }
        if (passes)
            break;
    }
    std::vector<float> table;
    for (u32 c = 0; c < type.width; ++c)
        for (u32 i = 0; i <= pieces; ++i)
            table.push_back(read_curve(keys, begin + length * float(i) / float(pieces), c, cubic));
    const auto room = tables::put(table);
    if (!room)
        wrong(expression.place, std::string(tables::no_room));
    const u32 first = *room;

    const Node scaled = g.multiply(g.subtract(at, g.number(begin)), g.number(float(pieces) / length));
    const Node place = g.smaller(g.larger(scaled, g.number(0)), g.number(float(pieces) - 0.001f));
    const Node index = g.to_int(place), t = g.subtract(place, g.to_float(index));
    Value made;
    made.type = type;
    for (u32 c = 0; c < type.width; ++c)
    {
        const u32 column = first + c * (pieces + 1);
        const Node a = g.table(g.int_add(index, g.whole(s32(column)))), b = g.table(g.int_add(index, g.whole(s32(column + 1))));
        made.parts[c] = g.add(a, g.multiply(g.subtract(b, a), t));
    }
    return made;
}

Value Script::draw(const Value& least, const Value& most, const bool steady, const u32 channel, const Place place)
{
    const auto& seed = steady ? m_around.steady_seed : m_around.seed;
    if (!seed)
        wrong(place, "there are no random numbers here");
    const Node base = seed();
    const u32 first = steady ? 0x10000 + channel * 4 : m_draws;
    Value made = least;
    for (u32 i = 0; i < least.type.width; ++i)
    {
        const Node bits = g.scatter(g.int_add(base, g.whole(s32((first + i) * 0x9e3779b9u))));
        made.parts[i] = g.add(least.parts[i], g.multiply(g.unit(bits), g.subtract(most.parts[i], least.parts[i])));
    }
    if (!steady)
        m_draws += least.type.width;
    return made;
}

// --------------------------------------------------------------------------------------------------------- Statements

void Script::run(const Statements& statements)
{
    for (const Statement& statement : statements)
    {
        if (m_frames.back().returned)
            return;
        // What is wrong with one statement does not hide what is wrong with the next, but a function has to be whole.
        if (m_frames.back().returns)
        {
            one(statement);
            continue;
        }
        try
        {
            one(statement);
        }
        catch (const Lost&)
        {}
        catch (const Endless&)
        {
            if (m_frames.size() > 1)
                throw;
            return;
        }
    }
}

void Script::run_for(const Node condition, const Statements& statements, const Place place)
{
    try
    {
        branch(condition, statements, {}, place);
    }
    catch (const Lost&)
    {}
    catch (const Endless&)
    {}
}

void Script::one(const Statement& statement)
{
    using Is = Statement::Kind;
    if (m_is_endless || ++m_done > most_done)
        endless(statement.place, std::format("a stage takes more than {} statements, those of its loops and of what it calls among them", most_done));
    switch (statement.kind)
    {
    case Is::Let:
    {
        begin_value(statement.target, value(*statement.value));
        break;
    }
    case Is::Assign: assign(statement); break;
    case Is::Call:
        if (statement.condition)
        {
            const Node condition = need(value(*statement.condition), types::truth, statement.condition->place, "'when'").parts[0];
            if (!g.is_constant(condition))
                under(condition, statement.place, [&] { call_module(*statement.value, statement.place); });
            else if (g.truth_of(condition))
                call_module(*statement.value, statement.place);
        }
        else
            call_module(*statement.value, statement.place);
        break;
    case Is::If: branch(statement); break;
    case Is::For: loop(statement); break;
    case Is::Return:
        if (!m_frames.back().returns)
            wrong(statement.place, "'return' stands in a function");
        m_frames.back().returned = value(*statement.value);
        break;
    }
}

void Script::assign(const Statement& statement)
{
    const auto parts = parts_of(statement.target);
    Value* local = nullptr;
    size_t taken = 1;
    std::string full;
    std::optional<Value> before;
    if (const auto known = m_frames.back().locals.find(parts[0]); known != m_frames.back().locals.end())
    {
        local = &known->second;
        before = *local;
    }
    else if (m_around.spaces.contains(parts[0]) && parts.size() > 1)
    {
        taken = own_parts(parts);
        full = m_around.full(joined(parts, 0, taken));
        if (!m_around.may_write(full) || (taken == 3 && parts[1] != "poured"))
            wrong(statement.place, std::format("'{}' cannot be written here", joined(parts, 0, taken)));
        before = read(full);
    }
    else
        wrong(statement.place, std::format("'{}' is not known here; a new value begins with 'let'", parts[0]));

    Value given = value(*statement.value);
    const bool is_part = taken < parts.size();
    if (!before && (is_part || statement.sign != "="))
        wrong(statement.place, std::format("'{}' has no value yet", statement.target));
    if (parts.size() > taken + 1)
        wrong(statement.place, std::format("'{}' is not known here", statement.target));

    const Value old = is_part ? member(*before, parts[taken], statement.place) : before.value_or(Value{});
    if (statement.sign != "=")
        given = binary(statement.sign.substr(0, 1), old, given, statement.place);
    if (before)
    {
        if (before->is_symbol() != given.is_symbol())
            need(given, before->is_symbol() ? Type{} : old.type, statement.place, statement.target);
        if (!given.is_symbol())
            given = need(given, old.type, statement.value->place, statement.target);
    }
    else if (given.is_symbol() || given.is_record())
        need(given, {}, statement.value->place, statement.target);
    if (is_part)
    {
        Value whole_value = *before;
        if (const auto field = std::ranges::find(whole_value.fields, parts[taken], &NamedValue::name);
            field != whole_value.fields.end())
            field->value = std::move(given);
        else
            for (size_t i = 0; i < parts[taken].size(); ++i)
                whole_value.parts[part_of(parts[taken][i])] = given.parts[i];
        given = std::move(whole_value);
    }
    if (local)
    {
        *local = std::move(given);
        return;
    }
    // What `solve` has already made a velocity of does nothing any more.
    constexpr std::string_view solved[]{"transient.force", "transient.drag", "transient.steady_force", "transient.most_speed", "transient.torque", "transient.rotational_drag"};
    if (full.starts_with("transient.") && has_called("solve") && std::ranges::find(solved, full) != std::end(solved))
        wrong(statement.place, std::format("'{}' comes after the forces have been solved: what moves the particles stands before 'solve' and 'collide'", full));
    write(full, std::move(given));
}

std::vector<Script::Given> Script::given_of(const std::vector<Argument>& arguments)
{
    std::vector<Given> given;
    for (const Argument& argument : arguments)
        given.push_back({argument.name, argument.value.get()});
    return given;
}

void Script::take_inputs(const std::vector<Input>& inputs, const std::span<const Given> given, const Place place, const std::string_view whose, Frame& frame)
{
    std::vector<const Expression*> values(inputs.size());
    size_t next = 0;
    for (const Given& argument : given)
    {
        size_t at = next;
        if (argument.name.empty())
            ++next;
        else
            at = size_t(std::ranges::find(inputs, argument.name, &Input::name) - inputs.begin());
        if (at >= inputs.size())
            wrong(argument.value->place, argument.name.empty() ? std::format("'{}' takes {} values", whose, inputs.size())
                                                               : std::format("'{}' has no '{}'", whose, argument.name));
        if (values[at])
            wrong(argument.value->place, std::format("'{}' of '{}' is given twice", inputs[at].name, whose));
        values[at] = argument.value;
    }
    for (size_t i = 0; i < inputs.size(); ++i)
    {
        const Input& input = inputs[i];
        Value made;
        if (input.type == "symbol")
        {
            made.symbol = input.symbols.empty() ? "none" : input.symbols.front();
            if (values[i])
            {
                const Value symbol = value(*values[i]);
                if (std::ranges::find(input.symbols, symbol.symbol) == input.symbols.end())
                {
                    std::string known;
                    for (const std::string& may : input.symbols)
                        known += (known.empty() ? "" : ", ") + may;
                    wrong(values[i]->place, std::format("'{}' of '{}' is one of {}", input.name, whose, known));
                }
                made = symbol;
            }
        }
        else
        {
            const auto type = type_named(input.type);
            if (input.type != "text" && !type)
                wrong(input.place, std::format("there is no type '{}'", input.type));
            if (values[i])
                made = value(*values[i]);
            else if (input.value)
            {
                // A default is read among the inputs before it.
                const Open open(m_frames, frame);
                made = value(*input.value);
            }
            else
                wrong(place, std::format("'{}' of '{}' has to be given", input.name, whose));
            if (type)
                made = need(made, *type, values[i] ? values[i]->place : input.place, std::format("'{}' of '{}'", input.name, whose));
            else if (!made.is_symbol())
                wrong(values[i] ? values[i]->place : input.place, std::format("'{}' of '{}' is a text", input.name, whose));
        }
        frame.locals.insert_or_assign(input.name, std::move(made));
    }
}

void Script::run_module(const std::string_view name, const std::span<const Given> given)
{
    const Module* const module = m_library.module(name);
    if (!module)
        return;
    const Deeper deeper(m_depth);
    try
    {
        Frame frame;
        frame.file = module->file;
        take_inputs(module->inputs, given, module->place, name, frame);
        const Open open(m_frames, std::move(frame));
        run(module->code);
    }
    catch (const Lost&)
    {}
    catch (const Endless&)
    {}
}

// Carries something out for some only: what it writes is written for them, and what it asks is asked for them.
template <typename Body>
void Script::under(const Node condition, const Place place, Body&& body)
{
    const Node outer = m_asked;
    const Values before = m_now;
    m_asked = g.both(m_asked, condition);
    try
    {
        body();
    }
    catch (...)
    {
        m_asked = outer;
        m_now = before;
        throw;
    }
    m_asked = outer;
    const Values after = std::exchange(m_now, before);
    merge(condition, after, before, m_now, place);
}

void Script::call_module(const Expression& call_of, const Place place)
{
    const Deeper deeper(m_depth);
    if (m_depth > deepest_call)
        endless(place, "modules call one another without an end");
    const std::string& name = call_of.text;
    if (name == "kill")
    {
        kill(m_asked);
        return;
    }
    if (name == "play" || name == "sound" || name == "carry" || name == "end")
    {
        if (std::ranges::find(call_of.arguments, "repeats", &Argument::name) != call_of.arguments.end())
            wrong(call_of.place, std::format("what repeats has to be ended: its ticket is kept, as in particle.trail = {}(...)", name));
        play(call_of);
        return;
    }
    if (name == "pour")
    {
        ask_cells(call_of);
        return;
    }
    if (name == "event" || name == "spawn")
    {
        emit(call_of);
        return;
    }
    const Module* const module = m_library.module(name, m_frames.back().file);
    if (!module)
    {
        if (m_library.function(name, m_frames.back().file) || find_builtin(name) || find_world_function(name) != no_node)
        {
            value(call_of);
            return;
        }
        wrong(place, std::format("there is no module '{}'", name));
    }
    if (!module->stages.empty() && std::ranges::find(module->stages, m_around.stage) == module->stages.end())
        wrong(place, std::format("'{}' does not stand in {}", name, m_around.stage));
    Frame frame;
    frame.file = module->file;
    take_inputs(module->inputs, given_of(call_of.arguments), place, name, frame);
    {
        const Open open(m_frames, std::move(frame));
        run(module->code);
    }
    m_called.insert(name);
}

// play("spark", position = ...) begins an effect and answers a ticket, carry(ticket, position = ...) takes it along and
// end(ticket) lets it live out. One that repeats begins anew when it is over, until it is ended. sound("fire\crackle", volume = ...)
// does the same with a sound. Without a position they are where the particle is.
Value Script::play(const Expression& expression)
{
    const bool is_sound = expression.text == "sound", begins = is_sound || expression.text == "play", is_carried = expression.text == "carry";
    if (expression.arguments.empty() || !expression.arguments[0].name.empty() || !m_around.child)
        wrong(expression.place, std::format("'{}' cannot stand here", expression.text));
    const Value what = value(*expression.arguments[0].value);
    if (begins && !what.is_symbol())
        wrong(expression.place, std::format("'{}' begins with the name of {}", expression.text, is_sound ? "a sound" : "an effect"));
    // play("smoke", user.density = 0.5) gives an effect some of its own numbers.
    std::vector<std::string> gives;
    std::vector<Node> given;
    for (const Argument& argument : expression.arguments)
        if (begins && !is_sound && argument.name.starts_with("user."))
        {
            gives.push_back(argument.name.substr(5));
            given.push_back(need(value(*argument.value), types::number, argument.value->place, argument.name).parts[0]);
        }
    if (gives.size() > Played::most_given)
        wrong(expression.place, std::format("an effect is given {} numbers at most", Played::most_given));
    std::vector<Node> arguments{asked(), begins ? g.whole(s32(m_around.child(what.symbol, is_sound, gives))) : need(what, types::whole, expression.place, expression.text).parts[0]};
    if (expression.text == "end")
    {
        g.call(world_end, arguments, true);
        return {};
    }
    size_t taken = 1 + given.size();
    const auto add = [&](const std::string_view name, const Type type, const std::initializer_list<float> otherwise, const bool may_be_given = true) {
        Value given;
        given.type = type;
        u32 i = 0;
        for (const float part : otherwise)
            given.parts[i++] = g.number(part);
        if (name == "position")
            if (const auto own = read("particle.position"))
                given = *own;
        for (const Argument& argument : expression.arguments)
            if (argument.name == name && may_be_given)
            {
                given = need(value(*argument.value), type, argument.value->place, name);
                ++taken;
            }
        arguments.insert(arguments.end(), given.parts.begin(), given.parts.begin() + type.width);
    };
    add("position", types::vec3, {0, 0, 0});
    add("rotation", types::vec4, {0, 0, 0, 1}, !is_sound);
    add("velocity", types::vec3, {0, 0, 0}, !is_sound);
    // What is carried is one or the other.
    const bool has_volume = is_sound || (is_carried && std::ranges::contains(expression.arguments, "volume", &Argument::name));
    add(has_volume ? "volume" : "scale", types::number, {1});
    Node repeats = g.number(0);
    if (const auto found = std::ranges::find(expression.arguments, "repeats", &Argument::name); begins && found != expression.arguments.end())
    {
        repeats = g.choose(need(value(*found->value), types::truth, found->value->place, "repeats").parts[0], g.number(1), repeats);
        ++taken;
    }
    arguments.push_back(repeats);
    add("pitch", types::number, {1}, is_sound || is_carried);
    arguments.insert(arguments.end(), given.begin(), given.end());
    if (taken != expression.arguments.size())
        wrong(expression.place, std::format("'{}' takes position{}{}", expression.text, is_sound ? ", volume and pitch" :
            is_carried ? ", rotation, velocity and scale, or volume and pitch for a sound" : ", rotation, velocity and scale", !begins ? "" : is_sound ? ", and repeats" : ", repeats, and numbers of its own as user.x"));
    const Node call = g.call(begins ? world_play : world_carry, arguments, true);
    return begins ? of(call != no_node ? g.answer(call, 0, Kind::Int) : g.whole(0), Kind::Int) : Value{};
}

// beside(density, 1, 0, 0) is what the cell next to this one has, cell_at(air.density, x, y, z) what the cell of a grid with
// these numbers has, sample(air.density, position) what there is at a place between the cells round it; with `held = x` it is x,
// held between the least and the greatest of those cells. pour(air.density,
// 0.5, position) divides something among the cells round a place, which find it as cell.poured.density.
Value Script::ask_cells(const Expression& expression)
{
    const std::string& what = expression.text;
    const bool pours = what == "pour", takes_place = pours || what == "sample";
    const size_t most = pours ? 3 : takes_place ? 2 : 4;
    std::vector<const Expression*> arguments;
    const Expression* held = nullptr;
    std::string edge;
    bool is_known = true;
    for (const Argument& one : expression.arguments)
        if (one.name.empty())
            arguments.push_back(one.value.get());
        else if (one.name == "held" && what == "sample")
            held = one.value.get();
        else if (one.name == "edge" && !pours)
            edge = value(*one.value).symbol;
        else
            is_known = false;
    if (!m_around.cells)
        wrong(expression.place, std::format("'{}' cannot stand here", what));
    if (arguments.size() < (takes_place ? most : 2) || arguments.size() > most || !is_known)
        wrong(expression.place, std::format("'{}' takes a name{} and {}", what, pours ? ", an amount" : "", takes_place ? "a place" : "one to three whole numbers"));

    // A name that a module has been given stands for itself.
    const Expression& of = *arguments[0];
    std::string name = of.text;
    if (of.kind != Expression::Kind::Name || m_frames.back().locals.contains(parts_of(of.text)[0]))
    {
        const Value given = value(of);
        if (!given.is_symbol())
            wrong(of.place, std::format("'{}' begins with the name of what the cells keep", what));
        name = given.symbol;
    }
    CellsAsk ask{what == "beside" ? CellsAsk::How::Beside : pours ? CellsAsk::How::Pour : takes_place ? CellsAsk::How::Sample : CellsAsk::How::At};
    ask.at = expression.place;
    ask.edge = edge;
    const auto parts = parts_of(name);
    size_t from = 0;
    if (parts.size() > 1 && parts[0] != "poured")
    {
        from = 1;
        if (parts[0] != "cell")
            ask.grid = parts[0];
    }
    const size_t taken = from + (parts[from] == "poured" && parts.size() > from + 1 ? 2 : 1);
    ask.name = joined(parts, from, taken);
    if (takes_place)
    {
        const Expression& place = *arguments[pours ? 2 : 1];
        const Value given = need(value(place), types::vec3, place.place, what);
        std::copy_n(given.parts.begin(), 3, ask.place.begin());
    }
    else
        for (size_t axis = 0; axis < 3; ++axis)
        {
            if (axis + 1 >= arguments.size())
            {
                ask.place[axis] = g.whole(0);
                continue;
            }
            const Expression& number = *arguments[axis + 1];
            const Value given = value(number);
            ask.place[axis] = given.type == types::whole ? given.parts[0] : g.to_int(g.floor(need(given, types::number, number.place, what).parts[0]));
        }
    if (pours || held)
        ask.amount = value(pours ? *arguments[1] : *held);
    ask.asked = pours ? asked() : g.truth(true);
    Value answer;
    if (const auto problem = m_around.cells(ask, answer))
        wrong(expression.place, *problem);
    for (size_t i = taken; i < parts.size(); ++i)
        answer = member(answer, parts[i], expression.place);
    return answer;
}

void Script::emit(const Expression& expression)
{
    const auto argument = [&](const std::string_view name) -> const Expression* {
        for (const Argument& given : expression.arguments)
            if (given.name == name)
                return given.value.get();
        return nullptr;
    };
    if (expression.text == "spawn")
    {
        if (!m_around.spawn)
            wrong(expression.place, "'spawn' stands in emitter.update");
        const auto taken = [&](const std::string_view name, const Type type, const Value& otherwise) {
            const Expression* const given = argument(name);
            return given ? need(value(*given), type, given->place, name) : otherwise;
        };
        Value count = taken("count", types::whole, whole(1));
        count.parts[0] = g.choose(m_asked, count.parts[0], g.whole(0));
        m_around.spawn(count, taken("first", types::number, number(0)), taken("every", types::number, number(0)),
            taken("group", types::whole, whole(0)));
        return;
    }

    if (expression.arguments.empty() || !expression.arguments[0].name.empty() || !m_around.event)
        wrong(expression.place, "'event' cannot stand here");
    const Value what = value(*expression.arguments[0].value);
    if (!what.is_symbol())
        wrong(expression.place, "'event' begins with a name");
    Emission emission{what.symbol, {}};
    for (size_t i = 1; i < expression.arguments.size(); ++i)
    {
        const Argument& given = expression.arguments[i];
        if (given.name.empty())
            wrong(given.value->place, "what an event tells has a name: event(hit, position = ...)");
        Value field = value(*given.value);
        if (field.is_symbol() || field.is_record())
            need(field, {}, given.value->place, given.name);
        emission.fields.emplace_back(given.name, std::move(field));
    }
    if (const Block* const channel = m_library.channel(emission.event))
    {
        // What all listeners of the world hear has one form, whoever tells it.
        std::vector<NamedValue> fields;
        for (const Property& property : channel->properties)
        {
            const Value otherwise = value(*property.value);
            const auto given = std::ranges::find(emission.fields, property.name, &NamedValue::name);
            const bool is_given = given != emission.fields.end();
            fields.emplace_back(property.name, is_given ? need(given->value, otherwise.type, expression.place, property.name) : otherwise);
            if (is_given)
                emission.fields.erase(given);
        }
        if (!emission.fields.empty())
            wrong(expression.place, std::format("the channel '{}' has no '{}'", channel->name, emission.fields.front().name));
        emission.fields = std::move(fields);
    }
    tell(emission.event, asked(), std::move(emission.fields));
}

void Script::tell(const std::string& event, const Node whom, std::vector<NamedValue> fields)
{
    const Emission emission{event, std::move(fields)};
    const u32 number = m_around.event(emission);
    if (number == nobody_hears)
        return;
    std::vector<Node> arguments{whom, g.whole(s32(number))};
    for (const auto& [name, field] : emission.fields)
        arguments.insert(arguments.end(), field.parts.begin(), field.parts.begin() + field.type.width);
    g.call(world_event, arguments, true);
}

void Script::merge(const Node condition, const Values& yes, const Values& no, Values& into, const Place place)
{
    // It had no value: whoever reads it reads the only one there is. Among those who have lived for a while there are such as
    // were never given one.
    const auto alone = [&](const std::string& name, const Value& value) {
        if (name.starts_with("particle.") && !m_around.stage.ends_with(".spawn"))
            wrong(place, std::format("'{}' is given to some only: all need a value of it from the birth on", name));
        into.insert_or_assign(name, value);
    };
    for (const auto& [name, value] : yes)
    {
        const auto other = no.find(name);
        if (other != no.end())
            into.insert_or_assign(name, merged(condition, name, value, other->second, place));
        else if (const auto first = m_first.find(name); first != m_first.end())
            into.insert_or_assign(name, merged(condition, name, value, first->second, place));
        else
            alone(name, value);
    }
    for (const auto& [name, value] : no)
        if (!yes.contains(name))
        {
            if (const auto first = m_first.find(name); first != m_first.end())
                into.insert_or_assign(name, merged(condition, name, first->second, value, place));
            else
                alone(name, value);
        }
}

// What a name is after a condition that some fulfil and others do not.
Value Script::merged(const Node condition, const std::string& name, Value yes, Value no, const Place place)
{
    if (same(yes, no))
        return yes;
    if (yes.is_symbol() || no.is_symbol())
        wrong(place, std::format("'{}' cannot be one text for some of the particles and another for the rest", name));
    if (yes.is_record() || no.is_record())
    {
        if (!std::ranges::equal(yes.fields, no.fields, {}, &NamedValue::name, &NamedValue::name))
            wrong(place, std::format("'{}' is not of one kind on both sides of the condition", name));
        for (size_t i = 0; i < yes.fields.size(); ++i)
            yes.fields[i].value = merged(condition, name + "." + yes.fields[i].name, yes.fields[i].value, no.fields[i].value, place);
        return yes;
    }
    const Type type = common(yes, no);
    const auto a = converted(yes, type), b = converted(no, type);
    if (!a || !b)
        wrong(place, std::format("'{}' is {} on one side of the condition and {} on the other", name, name_of(yes.type), name_of(no.type)));
    return choose(condition, *a, *b);
}

void Script::branch(const Statement& statement)
{
    const Node condition = need(value(*statement.condition), types::truth, statement.condition->place, "'if'").parts[0];
    if (g.is_constant(condition))
    {
        const Braces braces(m_frames.back());
        run(g.truth_of(condition) ? statement.body : statement.otherwise);
        return;
    }
    branch(condition, statement.body, statement.otherwise, statement.place);
}

void Script::branch(const Node condition, const Statements& yes_side, const Statements& no_side, const Place place)
{
    const Node outer = m_asked;
    const Values before = m_now, locals = m_frames.back().locals;
    const auto side = [&](const Node who, const Statements& statements) {
        m_now = before;
        m_frames.back().locals = locals;
        m_asked = who;
        try
        {
            const Braces braces(m_frames.back());
            run(statements);
        }
        catch (...)
        {
            m_now = before;
            m_frames.back().locals = locals;
            m_asked = outer;
            throw;
        }
        m_asked = outer;
        return std::pair(m_now, m_frames.back().locals);
    };
    const auto [yes, yes_locals] = side(g.both(outer, condition), yes_side);
    const auto [no, no_locals] = side(g.without(outer, condition), no_side);
    if (m_frames.back().returned)
        wrong(place, "'return' cannot stand under a condition that differs from particle to particle; '?' chooses a value");
    merge(condition, yes, no, m_now, place);
    m_frames.back().locals.clear();
    for (const auto& [name, was] : locals)
        m_frames.back().locals.emplace(name, merged(condition, name, yes_locals.at(name), no_locals.at(name), place));
}

void Script::loop(const Statement& statement)
{
    const auto bound = [&](const Expression& of_what) {
        const Node node = need(value(of_what), types::whole, of_what.place, "a loop's bound").parts[0];
        if (!g.is_constant(node))
            wrong(of_what.place, "how often a loop turns is a plain number");
        return g.whole_of(node);
    };
    const s32 begin = bound(*statement.value), end = bound(*statement.end);
    if (s64(end) - begin > most_turns)
        wrong(statement.place, std::format("a loop turns {} times at most", most_turns));
    for (s32 i = begin; i < end && !m_frames.back().returned; ++i)
    {
        const Braces braces(m_frames.back());
        begin_value(statement.target, whole(i));
        run(statement.body);
    }
}
} // namespace effects
