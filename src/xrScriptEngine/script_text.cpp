// Copyright (c) 2026 Grizzly
// Released under the MIT licence, see License.txt

#include "pch.hpp"

#include "script_text.hpp"

#include <algorithm>
#include <optional>
#include <utility>

namespace ScriptText
{
namespace
{
constexpr std::string_view of_the_file = "local ";
constexpr std::string_view of_all_scripts = "_G";
constexpr u32 deepest = 200; // blocks and expressions within one another, as many as the machine itself allows

enum class Kind : u8
{
    End,
    Name,
    Word,
    Number,
    Text,
    Sign
};

struct Token
{
    Kind kind = Kind::End;
    u32 line = 1;
    std::string_view text;
};

constexpr std::string_view words[]{"and", "break", "do", "else", "elseif", "end", "false", "for", "function",
    "goto", "if", "in", "local", "nil", "not", "or", "repeat", "return", "then", "true", "until", "while"};
constexpr std::string_view long_signs[]{"...", "..", "==", "~=", "<=", ">=", "::"};
constexpr std::string_view short_signs = "+-*/%^#<>=(){}[];:,.";
constexpr std::string_view operators[]{
    "+", "-", "*", "/", "^", "%", "..", "<", ">", "<=", ">=", "==", "~=", "and", "or"};
constexpr std::string_view loaders[]{"loadstring", "load", "loadfile", "dofile"};

bool is_one_of(const std::span<const std::string_view> list, const std::string_view text)
{
    return std::ranges::find(list, text) != list.end();
}

constexpr bool is_digit(const char c) { return c >= '0' && c <= '9'; }
constexpr bool is_line_end(const char c) { return c == '\n' || c == '\r'; }
constexpr bool is_space(const char c) { return c == ' ' || c == '\t' || c == '\v' || c == '\f'; }
constexpr bool is_of_name(const char c)
{
    return (c >= 'a' && c <= 'z') || (c >= 'A' && c <= 'Z') || is_digit(c) || c == '_' || u8(c) >= 0x80;
}

// ---- tokens -----------------------------------------------------------------------------------------------------

// Reads as the game's machine does, whose comments may also be those of C.
class Reader
{
public:
    explicit Reader(const std::string_view text) : m_text(text) {}

    // False for a text that is cut or holds what the language has not.
    bool read(xr_vector<Token>& tokens)
    {
        tokens.reserve(m_text.size() / 5 + 1);
        while (skip())
        {
            Token token;
            token.line = m_line;
            if (m_at < m_text.size() && !read(token))
                return false;
            tokens.push_back(token);
            if (token.kind == Kind::End)
                return true;
        }
        return false;
    }

private:
    std::string_view m_text;
    size_t m_at = 0;
    u32 m_line = 1;

    [[nodiscard]] char at(const size_t ahead = 0) const
    {
        return m_at + ahead < m_text.size() ? m_text[m_at + ahead] : '\0';
    }

    void line_end()
    {
        const char first = m_text[m_at++];
        if (is_line_end(at()) && at() != first)
            ++m_at;
        ++m_line;
    }

    // False: a comment that never ends.
    bool skip()
    {
        while (m_at < m_text.size())
        {
            if (is_line_end(at()))
                line_end();
            else if (is_space(at()))
                ++m_at;
            else if (at() == '-' && at(1) == '-')
            {
                m_at += 2;
                std::string_view comment;
                if (const auto level = bracket(); !level)
                    rest_of_line();
                else if (!long_text(*level, comment))
                    return false;
            }
            else if (at() == '/' && at(1) == '/')
                rest_of_line();
            else if (at() == '/' && at(1) == '*')
                comment_of_c();
            else
                break;
        }
        return true;
    }

    void rest_of_line()
    {
        while (m_at < m_text.size() && !is_line_end(at()))
            ++m_at;
    }

    void comment_of_c()
    {
        m_at += 2;
        while (m_at < m_text.size() && !(at() == '*' && at(1) == '/'))
        {
            if (is_line_end(at()))
                line_end();
            else
                ++m_at;
        }
        m_at = std::min(m_at + 2, m_text.size());
    }

    // The number of '=' in "[==[", when that is what stands here.
    [[nodiscard]] std::optional<size_t> bracket(const char side = '[') const
    {
        if (at() != side)
            return std::nullopt;
        size_t level = 0;
        while (at(level + 1) == '=')
            ++level;
        return at(level + 1) == side ? std::optional(level) : std::nullopt;
    }

    bool long_text(const size_t level, std::string_view& inside)
    {
        m_at += level + 2;
        if (is_line_end(at()))
            line_end();
        const size_t begin = m_at;
        while (m_at < m_text.size())
        {
            if (is_line_end(at()))
                line_end();
            else if (bracket(']') == level)
            {
                inside = m_text.substr(begin, m_at - begin);
                m_at += level + 2;
                return true;
            }
            else
                ++m_at;
        }
        return false;
    }

    bool quoted(std::string_view& inside)
    {
        const char quote = m_text[m_at++];
        const size_t begin = m_at;
        while (m_at < m_text.size() && !is_line_end(at()))
        {
            if (at() == quote)
            {
                inside = m_text.substr(begin, m_at++ - begin);
                return true;
            }
            if (m_text[m_at++] != '\\')
                continue;
            if (is_line_end(at()))
                line_end();
            else if (at() == 'z')
            {
                ++m_at;
                while (is_line_end(at()) || is_space(at()))
                    is_line_end(at()) ? line_end() : void(++m_at);
            }
            else
                ++m_at;
        }
        return false;
    }

    void number()
    {
        const char exponent = at() == '0' && (at(1) | 0x20) == 'x' ? 'p' : 'e';
        char last = '\0';
        while (is_of_name(at()) || at() == '.' || ((at() == '+' || at() == '-') && (last | 0x20) == exponent))
            last = m_text[m_at++];
    }

    bool read(Token& token)
    {
        const size_t begin = m_at;
        if (is_digit(at()) || (at() == '.' && is_digit(at(1))))
        {
            number();
            token.kind = Kind::Number;
        }
        else if (is_of_name(at()))
        {
            while (is_of_name(at()))
                ++m_at;
            token.kind = is_one_of(words, m_text.substr(begin, m_at - begin)) ? Kind::Word : Kind::Name;
        }
        else if (at() == '"' || at() == '\'')
        {
            token.kind = Kind::Text;
            return quoted(token.text);
        }
        else if (const auto level = bracket())
        {
            token.kind = Kind::Text;
            return long_text(*level, token.text);
        }
        else
        {
            const std::string_view rest = m_text.substr(begin);
            const auto sign =
                std::ranges::find_if(long_signs, [rest](const auto text) { return rest.starts_with(text); });
            if (sign == std::end(long_signs) && (!at() || !short_signs.contains(at())))
                return false;
            m_at += sign == std::end(long_signs) ? 1 : sign->size();
            token.kind = Kind::Sign;
        }
        token.text = m_text.substr(begin, m_at - begin);
        return true;
    }
};

// ---- what is written --------------------------------------------------------------------------------------------

constexpr u64 nothing_read = 14695981039346656037ull;

u64 mixed(const u64 hash, const u8 byte) { return (hash ^ byte) * 1099511628211ull; }

u64 mixed(u64 hash, const std::string_view text)
{
    for (size_t at = 0; at < text.size(); ++at)
    {
        // A line that ends within a text ends the same way in every file.
        const bool line_end = is_line_end(text[at]);
        hash = mixed(hash, line_end ? u8('\n') : u8(text[at]));
        if (line_end && at + 1 < text.size() && is_line_end(text[at + 1]) && text[at + 1] != text[at])
            ++at;
    }
    return mixed(hash, u8('\0'));
}

struct Range
{
    size_t begin = 0;
    size_t end = 0;
};

// A name something is given to while the file is read.
struct Unit
{
    xr_string name;
    u32 line = 0;
    Range text;
    bool function = false;
    bool method = false;
    bool local = false;
    bool conditional = false;
    xr_string alias;
    xr_vector<xr_string> reaches;
};

// What a function does to a name that is not its own, and what a line of the file does to a part of a value.
struct Change
{
    xr_string name;
    u32 line = 0;
    Range text;
    bool local = false;
    bool part = false;
    bool gives_function = false;
};

class Parser
{
public:
    explicit Parser(const std::span<const Token> tokens) : m_tokens(tokens) {}

    // False when it is no script.
    bool read()
    {
        block();
        return !m_failed && now().kind == Kind::End;
    }

    void give(xr_vector<Script::Function>& functions, xr_map<xr_string, u32>& index)
    {
        for (Unit& unit : m_units)
            add(unit, functions, index);
        // "local x" alone only says whose name it is.
        for (Unit& unit : m_empty)
        {
            if (!index.contains(Plain(unit.name)))
                add(unit, functions, index);
        }
        for (const Change& change : m_changes)
            add(change, functions, index);
        for (Script::Function& function : functions)
        {
            function.own = std::max<u64>(function.own, 1);
            std::ranges::sort(function.reaches);
            const auto same = std::ranges::unique(function.reaches);
            function.reaches.erase(same.begin(), same.end());
        }
    }

private:
    struct Local
    {
        std::string_view name;
        bool of_file = false;
    };

    // A name with all that follows it, or what stands in brackets.
    struct Place
    {
        std::string_view root;
        xr_string path; // ".class:method", as far as it is made of names
        bool whole = true; // and nothing else follows
        bool call = false;
    };

    std::span<const Token> m_tokens;
    size_t m_at = 0;
    bool m_failed = false;
    u32 m_depth = 0;
    u32 m_conditions = 0;
    size_t m_function_end = 0; // of the last function within an expression
    bool m_in_unit = false;
    Unit m_unit;
    xr_vector<Local> m_locals;
    xr_vector<Unit> m_units, m_empty;
    xr_vector<Change> m_changes;

    // ---- tokens
    [[nodiscard]] const Token& now() const { return m_tokens[m_at]; }
    [[nodiscard]] const Token& after() const { return m_tokens[std::min(m_at + 1, m_tokens.size() - 1)]; }
    [[nodiscard]] static bool is(const Token& token, const std::string_view text)
    {
        return (token.kind == Kind::Sign || token.kind == Kind::Word) && token.text == text;
    }
    [[nodiscard]] bool is(const std::string_view text) const { return is(now(), text); }

    void next()
    {
        if (m_at + 1 < m_tokens.size())
            ++m_at;
    }
    // Everything that reads stops at the end.
    void fail()
    {
        m_failed = true;
        m_at = m_tokens.size() - 1;
    }
    bool take(const std::string_view text)
    {
        if (!is(text))
            return false;
        next();
        return true;
    }
    void need(const std::string_view text)
    {
        if (!take(text))
            fail();
    }
    std::string_view name()
    {
        const Token& token = now();
        if (token.kind != Kind::Name)
        {
            fail();
            return {};
        }
        next();
        return token.text;
    }

    // ---- names
    void declare(const std::string_view name) { m_locals.push_back({name, !m_in_unit}); }

    [[nodiscard]] const Local* find(const std::string_view name) const
    {
        for (size_t i = m_locals.size(); i-- > 0;)
        {
            if (m_locals[i].name == name)
                return &m_locals[i];
        }
        return nullptr;
    }

    [[nodiscard]] bool is_of_file(const std::string_view name) const
    {
        const Local* const local = find(name);
        return local && local->of_file;
    }

    // What a unit reads. Of its own locals only "self" leads anywhere: to the other methods of its class.
    void use(const Place& place)
    {
        if (!m_in_unit || place.root.empty())
            return;
        const Local* const local = find(place.root);
        if (!local || local->of_file)
        {
            xr_string& reached = m_unit.reaches.emplace_back(local ? of_the_file : std::string_view());
            reached += place.root;
            reached += place.path;
        }
        else if (place.root == "self" && !place.path.empty())
        {
            const size_t end = m_unit.name.find_last_of(".:");
            if (end == xr_string::npos)
                return;
            const size_t second = place.path.find_first_of(".:", 1);
            m_unit.reaches.push_back(m_unit.name.substr(0, end) + place.path.substr(0, second));
        }
    }

    // ---- units
    void open(const std::string_view name, const u32 line, const bool local)
    {
        m_unit = Unit();
        m_unit.name = name;
        m_unit.line = line;
        m_unit.local = local;
        m_unit.conditional = m_conditions > 0;
        m_unit.text.begin = m_at;
        m_in_unit = true;
    }

    void close()
    {
        m_in_unit = false;
        m_unit.text.end = m_at;
        if (!m_unit.name.empty())
            m_units.push_back(std::move(m_unit));
    }

    // ---- blocks and statements
    [[nodiscard]] bool block_ends() const
    {
        return now().kind == Kind::End || is("end") || is("else") || is("elseif") || is("until");
    }

    void block()
    {
        if (++m_depth > deepest)
            fail();
        while (!block_ends())
        {
            if (take("return"))
            {
                if (!block_ends() && !is(";"))
                    expressions();
                take(";");
                break;
            }
            const size_t begin = m_at, units = m_units.size(), changes = m_changes.size();
            const bool outermost = !m_in_unit && !m_conditions;
            statement();
            if (!outermost)
                continue;
            // Of a value that is given under a condition the condition counts too, and what is given otherwise.
            for (size_t i = units; i < m_units.size(); ++i)
            {
                if (Unit& unit = m_units[i]; !unit.function && std::exchange(unit.conditional, false))
                    unit.text = {begin, m_at};
            }
            for (size_t i = changes; i < m_changes.size(); ++i)
            {
                if (m_changes[i].part)
                    m_changes[i].text = {begin, m_at};
            }
        }
        --m_depth;
    }

    void scope(const bool conditional = true)
    {
        const size_t locals = m_locals.size();
        m_conditions += conditional;
        block();
        m_conditions -= conditional;
        m_locals.resize(locals);
    }

    void statement()
    {
        if (take(";") || take("break"))
            return;
        if (take("if"))
        {
            do
            {
                expression();
                need("then");
                scope();
            } while (take("elseif"));
            if (take("else"))
                scope();
            return need("end");
        }
        if (take("while"))
        {
            expression();
            need("do");
            scope();
            return need("end");
        }
        if (take("do"))
        {
            scope(false);
            return need("end");
        }
        if (take("for"))
            return loop();
        if (take("repeat"))
        {
            const size_t locals = m_locals.size();
            ++m_conditions;
            block();
            need("until");
            expression();
            --m_conditions;
            return m_locals.resize(locals);
        }
        if (take("goto"))
        {
            name();
            return;
        }
        if (take("::"))
        {
            name();
            return need("::");
        }
        if (take("function"))
            return named_function();
        if (take("local"))
            return local_names();
        assignment_or_call();
    }

    void loop()
    {
        const size_t locals = m_locals.size();
        xr_vector<std::string_view> names{name()};
        if (take("="))
        {
            expression();
            need(",");
            expression();
            if (take(","))
                expression();
        }
        else
        {
            while (take(","))
                names.push_back(name());
            need("in");
            expressions();
        }
        need("do");
        ++m_conditions;
        for (const std::string_view each : names)
            declare(each);
        block();
        --m_conditions;
        m_locals.resize(locals);
        need("end");
    }

    void named_function()
    {
        // The machine counts such a function from the word itself, any other from its bracket.
        const u32 line = m_tokens[m_at - 1].line;
        Place place;
        place.root = name();
        bool method = false;
        while (!method && (is(".") || is(":")))
        {
            method = is(":");
            next();
            place.path += method ? ':' : '.';
            place.path += name();
        }
        if (m_in_unit)
        {
            use(place);
            change(place, m_at, true);
            return body(method);
        }
        open(xr_string(place.root) + place.path, line, place.path.empty() && is_of_file(place.root));
        m_unit.function = true;
        m_unit.method = method;
        body(method);
        close();
    }

    void local_names()
    {
        if (take("function"))
        {
            const std::string_view called = name();
            const u32 line = now().line;
            declare(called);
            if (m_in_unit)
                return body(false);
            open(called, line, true);
            m_unit.function = true;
            body(false);
            return close();
        }
        const u32 line = now().line;
        xr_vector<std::string_view> names{name()};
        while (take(","))
            names.push_back(name());
        const bool given = take("=");
        if (given && m_in_unit)
            expressions();
        else if (given)
        {
            xr_vector<Place> places(names.size());
            for (size_t i = 0; i < names.size(); ++i)
                places[i].root = names[i];
            values(places, true);
        }
        else if (!m_in_unit)
        {
            for (const std::string_view each : names)
            {
                Unit& unit = m_empty.emplace_back();
                unit.name = each;
                unit.line = line;
                unit.local = true;
            }
        }
        for (const std::string_view each : names)
            declare(each);
    }

    void assignment_or_call()
    {
        const size_t begin = m_at;
        const u32 line = now().line;
        xr_vector<Place> places{suffixed()};
        while (take(","))
            places.push_back(suffixed());
        const bool given = take("=");
        // Either one call or names that are given something.
        if (given ? std::ranges::any_of(places, &Place::call) : places.size() > 1 || !places.front().call)
            return fail();
        if (!given)
            return;
        if (!m_in_unit)
        {
            const size_t units = m_units.size();
            values(places, false);
            // A part of a value belongs to the value: "marks.camp = 3", "marks[name] = 3".
            for (const Place& place : places)
            {
                const xr_string whole = Plain(xr_string(place.root) + place.path);
                const bool function = std::any_of(m_units.begin() + units, m_units.end(),
                    [&](const Unit& unit) { return unit.function && Plain(unit.name) == whole; });
                if ((!place.whole || !place.path.empty()) && !function)
                    m_changes.push_back(
                        {xr_string(place.root), line, {begin, m_at}, is_of_file(place.root), true, false});
            }
            return;
        }
        for (size_t i = 0; i == 0 || take(","); ++i)
        {
            const bool starts = is("function");
            expression();
            if (i < places.size() && places[i].whole)
                change(places[i], begin, starts && m_function_end == m_at);
        }
        // The later values of a line belong to the change as much as the first.
        for (size_t i = m_changes.size(); i-- > 0 && m_changes[i].text.begin == begin;)
            m_changes[i].text.end = m_at;
    }

    // A unit gives something to a name that is no local of its own.
    void change(const Place& place, const size_t begin, const bool gives_function)
    {
        const Local* const local = find(place.root);
        if ((local && !local->of_file) || (!gives_function && !place.path.empty()) || place.root.empty())
            return;
        Change& made = m_changes.emplace_back();
        made.name = Plain(xr_string(place.root) + place.path);
        made.line = m_tokens[begin].line;
        made.text = {begin, m_at};
        made.local = local && place.path.empty();
        made.gives_function = gives_function;
    }

    // The values of a line of the file, each a unit under the name it is given to.
    void values(const std::span<const Place> places, const bool local)
    {
        size_t i = 0;
        do
        {
            const bool named = i < places.size() && places[i].whole;
            const bool starts = is("function");
            const bool of_file = named && places[i].path.empty() && (local || is_of_file(places[i].root));
            open(named ? xr_string(places[i].root) + places[i].path : xr_string(),
                starts ? after().line : now().line, of_file);
            const size_t from = m_at;
            expression();
            m_unit.function = starts && m_function_end == m_at;
            if (m_unit.function)
                m_unit.text.begin = from + 1;
            else if (!m_unit.conditional)
                m_unit.alias = alias(from);
            close();
        } while (++i, take(","));

        // The last call gives something to all the names that are left.
        for (; i < places.size(); ++i)
        {
            if (!places[i].whole || m_units.empty())
                continue;
            Unit unit = m_units.back();
            unit.name = xr_string(places[i].root) + places[i].path;
            unit.local = places[i].path.empty() && (local || is_of_file(places[i].root));
            m_units.push_back(std::move(unit));
        }
    }

    // "a.b.c" and nothing else.
    [[nodiscard]] xr_string alias(const size_t from) const
    {
        xr_string found;
        for (size_t i = from; i < m_at; ++i)
        {
            if ((i - from) % 2 ? !is(m_tokens[i], ".") : m_tokens[i].kind != Kind::Name)
                return {};
            found += m_tokens[i].text;
        }
        return !found.empty() && is_of_file(m_tokens[from].text) ? xr_string(of_the_file) + found : found;
    }

    // From the bracket of the parameters to the end.
    void body(const bool method)
    {
        const size_t locals = m_locals.size();
        const u32 conditions = std::exchange(m_conditions, 0u);
        if (method)
            declare("self");
        need("(");
        if (!is(")"))
        {
            do
            {
                if (take("..."))
                    break;
                declare(name());
            } while (take(","));
        }
        need(")");
        block();
        need("end");
        m_locals.resize(locals);
        m_conditions = conditions;
    }

    // ---- expressions
    void expressions()
    {
        do
            expression();
        while (take(","));
    }

    void expression()
    {
        if (++m_depth > deepest)
            fail();
        for (;;)
        {
            while (take("not") || take("-") || take("#"))
                ;
            simple();
            const bool is_text = now().kind != Kind::Sign && now().kind != Kind::Word;
            if (is_text || !is_one_of(operators, now().text))
                break;
            next();
        }
        --m_depth;
    }

    void simple()
    {
        constexpr std::string_view constants[]{"nil", "true", "false", "..."};
        const Kind kind = now().kind;
        if (kind == Kind::Number || kind == Kind::Text || (kind != Kind::Name && is_one_of(constants, now().text)))
            return next();
        if (is("{"))
            return table();
        if (take("function"))
        {
            body(false);
            m_function_end = m_at;
            return;
        }
        suffixed();
    }

    void table()
    {
        need("{");
        while (!is("}"))
        {
            if (take("["))
            {
                expression();
                need("]");
                need("=");
            }
            else if (now().kind == Kind::Name && is(after(), "="))
            {
                next();
                next();
            }
            expression();
            if (!take(",") && !take(";"))
                break;
        }
        need("}");
    }

    void arguments()
    {
        if (now().kind == Kind::Text)
            return next();
        if (is("{"))
            return table();
        need("(");
        if (!is(")"))
            expressions();
        need(")");
    }

    Place suffixed()
    {
        Place place;
        if (now().kind == Kind::Name)
            place.root = name();
        else
        {
            place.whole = false;
            if (!take("("))
            {
                fail();
                return place;
            }
            expression();
            need(")");
        }
        for (;;)
        {
            if (is(".") || is(":"))
            {
                const bool method = is(":");
                next();
                const std::string_view part = name();
                if (place.whole)
                {
                    place.path += method ? ':' : '.';
                    place.path += part;
                }
                place.call = method;
                if (method)
                {
                    place.whole = false;
                    arguments();
                }
            }
            else if (take("["))
            {
                expression();
                need("]");
                place.whole = place.call = false;
            }
            else if (is("(") || is("{") || now().kind == Kind::Text)
            {
                arguments();
                place.whole = false;
                place.call = true;
            }
            else
                break;
        }
        use(place);
        return place;
    }

    // ---- what comes of it
    [[nodiscard]] u64 mixed_in(u64 hash, const Range& range) const
    {
        for (size_t i = range.begin; i < range.end; ++i)
            hash = mixed(mixed(hash, u8(m_tokens[i].kind)), m_tokens[i].text);
        return hash;
    }

    [[nodiscard]] static bool is_loaded(const Unit& unit)
    {
        return std::ranges::any_of(unit.reaches, [](const xr_string& reached) {
            std::string_view name = reached;
            if (name.starts_with("_G."))
                name.remove_prefix(3);
            return is_one_of(loaders, name);
        });
    }

    void add(Unit& unit, xr_vector<Script::Function>& functions, xr_map<xr_string, u32>& index) const
    {
        const auto [place, first] = index.try_emplace(Plain(unit.name), u32(functions.size()));
        if (first)
        {
            functions.emplace_back().own = nothing_read;
            functions.back().data = true;
        }
        Script::Function& function = functions[place->second];
        function.undecidable |= unit.function ? !first || unit.conditional : !function.data || is_loaded(unit);
        function.data &= !unit.function;
        function.local = unit.local;
        function.line = unit.line;
        function.name = std::move(unit.name);
        function.alias = first ? std::move(unit.alias) : xr_string();
        function.own = mixed_in(mixed(function.own, u8(unit.method)), unit.text);
        function.reaches.insert(function.reaches.end(), std::make_move_iterator(unit.reaches.begin()),
            std::make_move_iterator(unit.reaches.end()));
    }

    void add(const Change& change, xr_vector<Script::Function>& functions, xr_map<xr_string, u32>& index) const
    {
        const auto found = index.find(change.name);
        if (found == index.end())
        {
            if (!change.gives_function)
                return;
            index.emplace(change.name, u32(functions.size()));
            Script::Function& function = functions.emplace_back();
            function.name = change.name;
            function.line = change.line;
            function.own = mixed_in(nothing_read, change.text);
            function.undecidable = true;
            function.local = change.local;
            return;
        }
        Script::Function& function = functions[found->second];
        if (change.gives_function || (!function.data && !change.part))
            function.undecidable = true;
        else if (function.data && (change.part || change.local))
        {
            function.own = mixed_in(function.own, change.text);
            function.alias.clear();
        }
    }
};

// ---- what is reached --------------------------------------------------------------------------------------------

struct Reached
{
    const Script* script = nullptr;
    const Script::Function* function = nullptr;
    xr_string name;
};

xr_string full_name(const Script& script, const Script::Function& function)
{
    return xr_string(script.name()) + '.' + function.name;
}

// The longest beginning of the path that this script gives something to; the rest of the path is left in it.
const Script::Function* longest(const Script& script, xr_string& path, const bool local)
{
    xr_string beginning = path;
    for (;;)
    {
        const size_t dot = beginning.rfind('.');
        const Script::Function* const found = script.find(beginning.c_str());
        if (found && (found->local == local || dot != xr_string::npos))
        {
            path.erase(0, beginning.size());
            return found;
        }
        if (dot == xr_string::npos)
            return nullptr;
        beginning.resize(dot);
    }
}

class Walk
{
public:
    Walk(const Library& library, const xr_set<xr_string>& asked) : m_library(library), m_asked(asked) {}

    // Everything the function reaches, itself first. Ends at one that cannot be told, which is then the last.
    xr_vector<Reached> all(const Script& script, const Script::Function& function)
    {
        add(script, function);
        for (size_t i = 0; i < m_reached.size(); ++i)
        {
            const Script& where = *m_reached[i].script;
            const Script::Function& what = *m_reached[i].function;
            if (what.undecidable)
            {
                m_reached.resize(i + 1);
                break;
            }
            for (const xr_string& name : what.reaches)
                follow(where, name);
        }
        return std::move(m_reached);
    }

private:
    const Library& m_library;
    const xr_set<xr_string>& m_asked;
    xr_vector<Reached> m_reached;
    xr_set<xr_string> m_seen;

    void add(const Script& script, const Script::Function& function)
    {
        xr_string name = full_name(script, function);
        if (m_seen.emplace(Plain(name)).second)
            m_reached.push_back({&script, &function, std::move(name)});
    }

    void visit(const Script& script, const Script::Function& function)
    {
        if (!m_asked.contains(Plain(full_name(script, function))))
            add(script, function);
    }

    void follow(const Script& from, const std::string_view name, const u32 names = 0)
    {
        const bool local = name.starts_with(of_the_file);
        const xr_string path = Plain(local ? name.substr(of_the_file.size()) : name);
        xr_string rest = path;
        if (const Script::Function* const found = longest(from, rest, local))
            take(from, *found, rest, names);
        else if (!local)
            follow_outside(path, names);
    }

    // A name of all scripts, or one of another script.
    void follow_outside(xr_string path, const u32 names)
    {
        const xr_string prefix = xr_string(of_all_scripts) + '.';
        if (path.starts_with(prefix))
            path.erase(0, prefix.size());

        const Script* const everywhere = m_library.script(xr_string(of_all_scripts).c_str());
        if (xr_string rest = path; everywhere)
        {
            const Script::Function* const found = longest(*everywhere, rest, false);
            // "level = level" there gives nothing new.
            if (found && Plain(found->alias) != Plain(found->name))
                return take(*everywhere, *found, rest, names);
        }
        const size_t dot = path.find('.');
        if (dot == xr_string::npos)
            return;
        const Script* const other = m_library.script(path.substr(0, dot).c_str());
        if (!other)
            return;
        path.erase(0, dot + 1);
        if (const Script::Function* const found = longest(*other, path, false))
            take(*other, *found, path, names);
    }

    // Another name of something leads on to it; one that is the same in both places is as if it were not there.
    void take(const Script& script, const Script::Function& found, const xr_string& rest, const u32 names)
    {
        constexpr u32 most_names = 8;
        if (found.alias.empty() || names >= most_names)
            return visit(script, found);
        std::string_view alias = found.alias;
        const bool outside = !alias.starts_with(of_the_file);
        if (alias.starts_with("_G."))
            alias.remove_prefix(3);
        const xr_string target = xr_string(alias) + rest;
        if (outside && Plain(alias) == Plain(found.name))
            return follow_outside(target, names + 1);
        visit(script, found);
        follow(script, target, names + 1);
    }
};

struct Kept
{
    xr_set<xr_string> names;
    Library library;
};

Kept& kept()
{
    static Kept of_the_machine;
    return of_the_machine;
}
} // namespace

xr_string Plain(const std::string_view name)
{
    xr_string plain(name);
    std::ranges::replace(plain, ':', '.');
    return plain;
}

Script::Script(const pcstr name, const std::span<const char> text) : m_name(name)
{
    xr_vector<Token> tokens;
    if (!Reader(std::string_view(text.data(), text.size())).read(tokens))
        return;
    Parser parser(tokens);
    if (parser.read())
        parser.give(m_functions, m_index);
}

const Script::Function* Script::find(const pcstr name) const
{
    const auto found = m_index.find(Plain(name));
    return found == m_index.end() ? nullptr : &m_functions[found->second];
}

void Library::add(const pcstr script, const std::span<const char> text)
{
    m_scripts.insert_or_assign(xr_string(script), Script(script, text));
}

const Script* Library::script(const pcstr name) const
{
    const auto found = m_scripts.find(xr_string(name));
    return found == m_scripts.end() ? nullptr : &found->second;
}

const Script::Function* Library::function(const pcstr name) const
{
    const std::string_view whole = name;
    const size_t dot = whole.find('.');
    if (dot == std::string_view::npos)
        return nullptr;
    const Script* const where = script(xr_string(whole.substr(0, dot)).c_str());
    return where ? where->find(name + dot + 1) : nullptr;
}

u64 Library::digest(const pcstr function, xr_vector<xr_string>* const reached, const xr_set<xr_string>& asked) const
{
    if (reached)
        reached->clear();
    const Script::Function* const first = this->function(function);
    if (!first)
        return 0;

    const std::string_view whole = function;
    const Script& where = *script(xr_string(whole.substr(0, whole.find('.'))).c_str());
    xr_vector<Reached> all = Walk(*this, asked).all(where, *first);
    if (reached)
    {
        for (const Reached& each : all)
            reached->push_back(each.name);
    }
    if (all.back().function->undecidable)
        return 0;

    // The order in which they were found depends on the order of the names in the text of others.
    std::ranges::sort(all, {}, &Reached::name);
    u64 digest = nothing_read;
    for (const Reached& each : all)
    {
        digest = mixed(digest, Plain(each.name));
        for (u32 byte = 0; byte < sizeof(u64); ++byte)
            digest = mixed(digest, u8(each.function->own >> (byte * 8)));
    }
    return std::max<u64>(digest, 1);
}

void Keep(const std::span<const xr_string> scripts)
{
    kept() = Kept();
    kept().names.insert(scripts.begin(), scripts.end());
}

const Library& Loaded() { return kept().library; }

void Loaded(const pcstr script, const std::span<const char> text)
{
    if (kept().names.contains(script))
        kept().library.add(script, text);
}
} // namespace ScriptText
