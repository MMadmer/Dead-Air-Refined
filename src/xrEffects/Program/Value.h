// Copyright (c) 2026 Grizzly
// Released under the MIT licence, see License.txt
#pragma once

#include "Graph.h"

#include <array>
#include <optional>
#include <span>
#include <string>
#include <string_view>

namespace effects
{
struct Type
{
    Kind kind = Kind::Float;
    u8 width = 1;

    bool operator==(const Type&) const = default;
};
namespace types
{
constexpr Type number{Kind::Float, 1}, vec2{Kind::Float, 2}, vec3{Kind::Float, 3}, vec4{Kind::Float, 4};
constexpr Type whole{Kind::Int, 1}, truth{Kind::Truth, 1};
} // namespace types
// float, vec2, vec3, vec4, color, quat, int, bool
std::optional<Type> type_named(std::string_view name);
std::string name_of(Type type);

// What an expression is while a stage is compiled: a number or a vector of them, or a word that only the compiler reads.
struct NamedValue;
struct Value
{
    Type type;
    std::array<Node, 4> parts{no_node, no_node, no_node, no_node};
    std::string symbol; // a word, or a text
    std::vector<NamedValue> fields; // of what a function answers with several values

    bool is_symbol() const { return !symbol.empty(); }
    bool is_record() const;
};
struct NamedValue
{
    std::string name;
    Value value;
};
inline bool Value::is_record() const { return !fields.empty(); }

// Which numbers of a page belong to which name.
struct Layout
{
    struct Entry
    {
        std::string name;
        Type type;
        u32 slot;
    };
    std::vector<Entry> entries;
    u32 slots = 0;

    const Entry* find(std::string_view name) const;
    const Entry& add(std::string_view name, Type type);
};

// The names every effect knows, with what they are before anything is written into them.
struct Standard
{
    std::string_view name;
    Type type;
    std::array<float, 4> value;
};
const Standard* find_standard(std::string_view name);
std::span<const Standard> standard_names();
} // namespace effects
