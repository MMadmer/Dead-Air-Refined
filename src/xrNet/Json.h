// Copyright (c) 2026 Grizzly
// Released under the MIT licence, see License.txt

#pragma once

// A JSON document as a tree. Servers answer in it; the engine's own files are not JSON.

#include <cstdint>
#include <optional>
#include <string>
#include <string_view>
#include <utility>
#include <vector>

namespace Net
{
class Json
{
public:
    enum class Type : std::uint8_t
    {
        Null,
        Bool,
        Number,
        String,
        Array,
        Object
    };

    // One value and nothing after it, no deeper than 64 levels; otherwise nothing.
    static std::optional<Json> Parse(std::string_view text);

    bool Is(Type type) const { return m_type == type; }

    // The elements of an array, the members of an object in the order of the text; empty for every other value.
    const std::vector<Json>& Items() const { return m_items; }
    const std::vector<std::pair<std::string, Json>>& Members() const { return m_members; }

    // A member of an object, or null.
    const Json* Find(std::string_view key) const;

    // What a value holds; a value of another type holds an empty text, false and no number.
    const std::string& Text() const;
    bool Bool() const { return m_type == Type::Bool && m_bool; }
    std::optional<std::uint64_t> Unsigned() const;
    std::optional<double> Number() const;

    // The same of a member.
    const std::string& Text(std::string_view key) const;
    bool Bool(std::string_view key) const;
    std::optional<std::uint64_t> Unsigned(std::string_view key) const;
    std::optional<double> Number(std::string_view key) const;

private:
    friend class JsonParser;

    Type m_type{};
    bool m_bool{};
    std::string m_text; // of a string, and of a number as it was written
    std::vector<Json> m_items;
    std::vector<std::pair<std::string, Json>> m_members;
};
} // namespace Net
