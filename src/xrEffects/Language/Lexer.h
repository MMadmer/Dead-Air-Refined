// Copyright (c) 2026 Grizzly
// Released under the MIT licence, see License.txt
#pragma once

#include "Syntax.h"

namespace effects
{
struct Token
{
    enum class Kind : u8
    {
        End,
        Name,
        Number,
        Text,
        Sign,
    };

    Kind kind = Kind::End;
    bool whole = false; // a number without a point
    Place place;
    std::string_view text; // of a text what stands between its quotes
    double number = 0;

    bool is(std::string_view sign) const { return kind == Kind::Sign && text == sign; }
    bool is_name(std::string_view name) const { return kind == Kind::Name && text == name; }
};

class Lexer
{
    std::string_view m_text;
    size_t m_at = 0;
    Place m_place;

    void step();
    void pass_blanks();

public:
    explicit Lexer(std::string_view text, const std::string* file = nullptr);
    // The next token; one of the kind Sign with a character no sign has is told as wrong by who reads it.
    Token next();
};
} // namespace effects
