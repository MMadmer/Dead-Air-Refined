// Copyright (c) 2026 Grizzly
// Released under the MIT licence, see License.txt

#include "Json.h"

#include <algorithm>
#include <charconv>

namespace Net
{
class JsonParser
{
public:
    explicit JsonParser(std::string_view text) : m_text(text) {}

    bool Document(Json& out)
    {
        if (!Value(out, 0))
            return false;
        Space();
        return m_at == m_text.size();
    }

private:
    static constexpr int MaximumDepth = 64;

    char Next() const { return m_at < m_text.size() ? m_text[m_at] : '\0'; }

    void Space()
    {
        while (Next() == ' ' || Next() == '\t' || Next() == '\r' || Next() == '\n')
            ++m_at;
    }

    bool Take(char c)
    {
        Space();
        if (m_at == m_text.size() || m_text[m_at] != c)
            return false;
        ++m_at;
        return true;
    }

    bool Word(std::string_view word)
    {
        if (!m_text.substr(m_at).starts_with(word))
            return false;
        m_at += word.size();
        return true;
    }

    bool Value(Json& out, int depth)
    {
        Space();
        switch (Next())
        {
        case '{': return depth < MaximumDepth && Object(out, depth);
        case '[': return depth < MaximumDepth && Array(out, depth);
        case '"': out.m_type = Json::Type::String; return String(out.m_text);
        case 't': out.m_type = Json::Type::Bool; return out.m_bool = Word("true");
        case 'f': out.m_type = Json::Type::Bool; return Word("false");
        case 'n': return Word("null");
        default: out.m_type = Json::Type::Number; return Number(out.m_text);
        }
    }

    bool Object(Json& out, int depth)
    {
        out.m_type = Json::Type::Object;
        ++m_at;
        if (Take('}'))
            return true;
        do
        {
            auto& [key, value] = out.m_members.emplace_back();
            Space();
            if (!String(key) || !Take(':') || !Value(value, depth + 1))
                return false;
        } while (Take(','));
        return Take('}');
    }

    bool Array(Json& out, int depth)
    {
        out.m_type = Json::Type::Array;
        ++m_at;
        if (Take(']'))
            return true;
        do
        {
            if (!Value(out.m_items.emplace_back(), depth + 1))
                return false;
        } while (Take(','));
        return Take(']');
    }

    bool Digits(std::string& out)
    {
        const std::size_t first = m_at;
        while (Next() >= '0' && Next() <= '9')
            ++m_at;
        out.append(m_text.substr(first, m_at - first));
        return m_at != first;
    }

    bool Number(std::string& out)
    {
        const auto mark = [&](std::string_view marks)
        {
            if (m_at == m_text.size() || marks.find(m_text[m_at]) == std::string_view::npos)
                return false;
            out += m_text[m_at++];
            return true;
        };
        mark("-");
        if (!Digits(out) || (mark(".") && !Digits(out)))
            return false;
        if (!mark("eE"))
            return true;
        mark("+-");
        return Digits(out);
    }

    bool Unit(std::uint32_t& unit)
    {
        const std::string_view digits = m_text.substr(m_at, 4);
        const auto [end, failure] = std::from_chars(digits.data(), digits.data() + digits.size(), unit, 16);
        m_at += digits.size();
        return digits.size() == 4 && failure == std::errc{} && end == digits.data() + 4;
    }

    // A character outside the first plane is written as two units; half of such a pair is no character.
    bool Escaped(std::string& out)
    {
        std::uint32_t code = 0;
        if (!Unit(code))
            return false;
        if (code >= 0xd800 && code < 0xdc00 && m_text.substr(m_at).starts_with("\\u"))
        {
            const std::size_t at = m_at;
            std::uint32_t low = 0;
            m_at += 2;
            if (!Unit(low))
                return false;
            if (low >= 0xdc00 && low < 0xe000)
                code = 0x10000 + ((code - 0xd800) << 10) + (low - 0xdc00);
            else
                m_at = at;
        }
        if (code >= 0xd800 && code < 0xe000)
            code = 0xfffd;
        const auto put = [&](std::uint32_t byte) { out += static_cast<char>(byte); };
        if (code < 0x80)
            put(code);
        else if (code < 0x800)
            put(0xc0 | code >> 6), put(0x80 | (code & 63));
        else if (code < 0x10000)
            put(0xe0 | code >> 12), put(0x80 | (code >> 6 & 63)), put(0x80 | (code & 63));
        else
            put(0xf0 | code >> 18), put(0x80 | (code >> 12 & 63)), put(0x80 | (code >> 6 & 63)), put(0x80 | (code & 63));
        return true;
    }

    bool String(std::string& out)
    {
        if (Next() != '"')
            return false;
        ++m_at;
        while (m_at < m_text.size())
        {
            const std::size_t stop = std::min(m_text.find_first_of("\"\\", m_at), m_text.size());
            out.append(m_text.substr(m_at, stop - m_at));
            m_at = stop;
            if (Next() == '"')
            {
                ++m_at;
                return true;
            }
            ++m_at;
            const char escape = Next();
            ++m_at;
            switch (escape)
            {
            case '"':
            case '\\':
            case '/': out += escape; break;
            case 'b': out += '\b'; break;
            case 'f': out += '\f'; break;
            case 'n': out += '\n'; break;
            case 'r': out += '\r'; break;
            case 't': out += '\t'; break;
            case 'u':
                if (!Escaped(out))
                    return false;
                break;
            default: return false;
            }
        }
        return false;
    }

    std::string_view m_text;
    std::size_t m_at{};
};

namespace
{
const std::string NoText;
}

std::optional<Json> Json::Parse(std::string_view text)
{
    Json out;
    return JsonParser(text).Document(out) ? std::optional<Json>(std::move(out)) : std::nullopt;
}

const Json* Json::Find(std::string_view key) const
{
    for (const auto& [name, value] : m_members)
        if (name == key)
            return &value;
    return nullptr;
}

const std::string& Json::Text() const { return m_type == Type::String ? m_text : NoText; }

std::optional<std::uint64_t> Json::Unsigned() const
{
    std::uint64_t value = 0;
    const char* const end = m_text.data() + m_text.size();
    if (m_type != Type::Number)
        return std::nullopt;
    const auto [last, failure] = std::from_chars(m_text.data(), end, value);
    return failure == std::errc{} && last == end ? std::optional(value) : std::nullopt;
}

std::optional<double> Json::Number() const
{
    double value = 0;
    const char* const end = m_text.data() + m_text.size();
    if (m_type != Type::Number)
        return std::nullopt;
    const auto [last, failure] = std::from_chars(m_text.data(), end, value);
    return failure == std::errc{} && last == end ? std::optional(value) : std::nullopt;
}

const std::string& Json::Text(std::string_view key) const
{
    const Json* const member = Find(key);
    return member ? member->Text() : NoText;
}

bool Json::Bool(std::string_view key) const
{
    const Json* const member = Find(key);
    return member && member->Bool();
}

std::optional<std::uint64_t> Json::Unsigned(std::string_view key) const
{
    const Json* const member = Find(key);
    return member ? member->Unsigned() : std::nullopt;
}

std::optional<double> Json::Number(std::string_view key) const
{
    const Json* const member = Find(key);
    return member ? member->Number() : std::nullopt;
}
} // namespace Net
