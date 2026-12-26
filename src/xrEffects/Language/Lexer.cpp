// Copyright (c) 2026 Grizzly
// Released under the MIT licence, see License.txt
#include "stdafx.h"
#include "Lexer.h"

#include <array>
#include <charconv>

namespace effects
{
namespace
{
constexpr std::array signs{"==", "!=", "<=", ">=", "&&", "||", "+=", "-=", "*=", "/=", ".."};

bool is_letter(const char c) { return (c >= 'a' && c <= 'z') || (c >= 'A' && c <= 'Z') || c == '_'; }
bool is_digit(const char c) { return c >= '0' && c <= '9'; }
} // namespace

Lexer::Lexer(std::string_view text, const std::string* const file) : m_text(text), m_place{1, 1, file}
{
    if (m_text.starts_with("\xEF\xBB\xBF"))
        m_text.remove_prefix(3);
}

void Lexer::step()
{
    if (m_text[m_at++] == '\n')
        m_place = {m_place.line + 1, 1, m_place.file};
    else
        ++m_place.column;
}

void Lexer::pass_blanks()
{
    while (m_at < m_text.size())
    {
        const std::string_view rest = m_text.substr(m_at);
        if (rest.starts_with("//"))
            while (m_at < m_text.size() && m_text[m_at] != '\n')
                step();
        else if (rest.starts_with("/*"))
        {
            const size_t end = m_text.find("*/", m_at + 2);
            const size_t stop = end == std::string_view::npos ? m_text.size() : end + 2;
            while (m_at < stop)
                step();
        }
        else if (u8(rest.front()) <= ' ')
            step();
        else
            return;
    }
}

Token Lexer::next()
{
    pass_blanks();
    Token token;
    token.place = m_place;
    if (m_at >= m_text.size())
        return token;

    const size_t begin = m_at;
    const char first = m_text[begin];
    const auto take = [&](const Token::Kind kind, const size_t length) {
        token.kind = kind;
        token.text = m_text.substr(begin, length);
        while (m_at < begin + length)
            step();
    };

    if (is_letter(first))
    {
        // A name goes on over its points: particle.position.x is one.
        size_t end = begin + 1;
        while (end < m_text.size() &&
            (is_letter(m_text[end]) || is_digit(m_text[end]) ||
                (m_text[end] == '.' && end + 1 < m_text.size() && is_letter(m_text[end + 1]))))
            ++end;
        take(Token::Kind::Name, end - begin);
        return token;
    }

    if (is_digit(first) || (first == '.' && begin + 1 < m_text.size() && is_digit(m_text[begin + 1])))
    {
        // (0..4 is a range, not a number with a point.)
        size_t end = begin;
        bool whole = true;
        while (end < m_text.size() && is_digit(m_text[end]))
            ++end;
        if (end < m_text.size() && m_text[end] == '.' && !(end + 1 < m_text.size() && m_text[end + 1] == '.'))
        {
            whole = false;
            for (++end; end < m_text.size() && is_digit(m_text[end]);)
                ++end;
        }
        if (end < m_text.size() && (m_text[end] == 'e' || m_text[end] == 'E'))
        {
            size_t power = end + 1;
            if (power < m_text.size() && (m_text[power] == '+' || m_text[power] == '-'))
                ++power;
            if (power < m_text.size() && is_digit(m_text[power]))
            {
                whole = false;
                for (end = power; end < m_text.size() && is_digit(m_text[end]);)
                    ++end;
            }
        }
        take(Token::Kind::Number, end - begin);
        token.whole = whole;
        std::from_chars(token.text.data(), token.text.data() + token.text.size(), token.number);
        return token;
    }

    if (first == '"')
    {
        const size_t end = std::min(m_text.find_first_of("\"\n", begin + 1), m_text.size());
        const bool closed = end < m_text.size() && m_text[end] == '"';
        take(closed ? Token::Kind::Text : Token::Kind::Sign, end + closed - begin);
        if (closed)
            token.text = token.text.substr(1, token.text.size() - 2);
        return token;
    }

    for (const std::string_view sign : signs)
        if (m_text.substr(begin).starts_with(sign))
        {
            take(Token::Kind::Sign, sign.size());
            return token;
        }
    take(Token::Kind::Sign, 1);
    return token;
}
} // namespace effects
