// Copyright (c) 2026 Grizzly
// Released under the MIT licence, see License.txt
#include "stdafx.h"
#include "Lexer.h"

#include <format>

namespace effects
{
std::string to_text(const Problem& problem)
{
    return std::format("{}({},{}): {}: {}", problem.file, problem.place.line, problem.place.column,
        problem.warning ? "warning" : "error", problem.text);
}

const Property* Block::find(const std::string_view property) const
{
    for (const Property& p : properties)
        if (p.name == property)
            return &p;
    return nullptr;
}

namespace
{
constexpr u32 deepest = 64; // of expressions and blocks within one another

// Thrown where the text cannot be read on, caught at the next statement or block.
struct Lost
{};

struct Binding
{
    std::string_view sign;
    u32 strength;
};
constexpr Binding bindings[]{{"||", 1}, {"&&", 2}, {"==", 3}, {"!=", 3}, {"<", 4}, {">", 4}, {"<=", 4}, {">=", 4}, {"+", 5}, {"-", 5},
    {"*", 6}, {"/", 6}, {"%", 6}};

class Parser
{
    std::shared_ptr<const std::string> m_file;
    Lexer m_lexer;
    Token m_token;
    Token m_ahead;
    std::vector<Problem>& m_problems;
    u32 m_depth = 0;
    u32 m_last_line = 0; // of the token taken last: a statement may end with its line

    struct Deeper
    {
        Parser& parser;
        explicit Deeper(Parser& p) : parser(p)
        {
            if (++p.m_depth > deepest)
                p.wrong("this is nested too deep");
        }
        ~Deeper() { --parser.m_depth; }
    };

    [[noreturn]] void wrong(std::string text) { wrong(m_token.place, std::move(text)); }
    [[noreturn]] void wrong(const Place place, std::string text)
    {
        m_problems.push_back({*m_file, place, std::move(text)});
        throw Lost{};
    }

    Token take()
    {
        const Token token = m_token;
        m_last_line = token.place.line;
        m_token = m_ahead;
        m_ahead = m_lexer.next();
        return token;
    }
    bool pass(const std::string_view sign)
    {
        if (!m_token.is(sign))
            return false;
        take();
        return true;
    }
    static std::string shown(const Token& token)
    {
        return token.kind == Token::Kind::End ? "the end of the file" : std::format("'{}'", token.text);
    }
    void need(const std::string_view sign)
    {
        if (!pass(sign))
            wrong(std::format("'{}' is expected here, not {}", sign, shown(m_token)));
    }
    std::string need_name(const std::string_view what)
    {
        if (m_token.kind != Token::Kind::Name)
            wrong(std::format("{} is expected here, not {}", what, shown(m_token)));
        return std::string(take().text);
    }

    // On to where the next statement begins: past the `;` of this one, or in front of the brace that closes its block.
    void find_way()
    {
        for (u32 depth = 0; m_token.kind != Token::Kind::End; take())
        {
            if (m_token.is("{"))
                ++depth;
            else if (m_token.is("}"))
            {
                if (!depth)
                    return;
                if (!--depth)
                {
                    take();
                    return;
                }
            }
            else if (!depth && m_token.is(";"))
            {
                take();
                return;
            }
        }
    }

    static ExpressionPtr make(const Expression::Kind kind, const Place place, std::string text = {})
    {
        auto made = std::make_unique<Expression>();
        made->kind = kind;
        made->place = place;
        made->text = std::move(text);
        return made;
    }

    std::vector<Argument> arguments()
    {
        std::vector<Argument> all;
        need("(");
        if (pass(")"))
            return all;
        do
        {
            Argument& argument = all.emplace_back();
            if (m_token.kind == Token::Kind::Name && m_ahead.is("="))
            {
                argument.name = take().text;
                take();
            }
            argument.value = expression();
        } while (pass(","));
        need(")");
        return all;
    }

    // curve linear (x) { 0: 1, 1: (1, 0, 0) }
    ExpressionPtr curve(const Place place)
    {
        auto made = make(Expression::Kind::Curve, place, "cubic");
        if (m_token.kind == Token::Kind::Name)
            made->text = take().text;
        need("(");
        made->arguments.push_back({{}, expression()});
        need(")");
        need("{");
        while (!m_token.is("}"))
        {
            const bool minus = pass("-");
            if (m_token.kind != Token::Kind::Number)
                wrong(std::format("a key of the curve is expected here, not {}", shown(m_token)));
            const Token at = take();
            need(":");
            made->keys.push_back({float(minus ? -at.number : at.number), expression()});
            if (!pass(","))
                break;
        }
        need("}");
        if (made->keys.empty())
            wrong(place, "a curve has one key at least");
        return made;
    }

    ExpressionPtr simple()
    {
        const Token token = m_token;
        switch (token.kind)
        {
        case Token::Kind::Number:
        {
            take();
            auto made = make(Expression::Kind::Number, token.place);
            made->number = token.number;
            made->whole = token.whole;
            return made;
        }
        case Token::Kind::Text: take(); return make(Expression::Kind::Text, token.place, std::string(token.text));
        case Token::Kind::Name:
        {
            take();
            if (token.text == "true" || token.text == "false")
            {
                auto made = make(Expression::Kind::Truth, token.place);
                made->number = token.text == "true";
                return made;
            }
            if (token.text == "curve")
                return curve(token.place);
            if (!m_token.is("("))
                return make(Expression::Kind::Name, token.place, std::string(token.text));
            auto made = make(Expression::Kind::Call, token.place, std::string(token.text));
            made->arguments = arguments();
            return made;
        }
        default: break;
        }

        if (!pass("("))
            wrong(std::format("a value is expected here, not {}", shown(m_token)));
        auto first = expression();
        if (pass(")"))
            return first;
        auto made = make(Expression::Kind::Vector, token.place);
        made->arguments.push_back({{}, std::move(first)});
        while (pass(","))
            made->arguments.push_back({{}, expression()});
        need(")");
        if (made->arguments.size() > 4)
            wrong(token.place, "a vector has four parts at most");
        return made;
    }

    ExpressionPtr unary()
    {
        const Deeper deeper(*this);
        if (m_token.is("-") || m_token.is("!"))
        {
            const Token sign = take();
            auto made = make(Expression::Kind::Unary, sign.place, std::string(sign.text));
            made->arguments.push_back({{}, unary()});
            return made;
        }
        auto made = simple();
        while (m_token.is(".") && m_ahead.kind == Token::Kind::Name)
        {
            const Place place = take().place;
            auto member = make(Expression::Kind::Member, place, std::string(take().text));
            member->arguments.push_back({{}, std::move(made)});
            made = std::move(member);
        }
        return made;
    }

    ExpressionPtr binary(const u32 weakest)
    {
        auto left = unary();
        for (;;)
        {
            const Binding* found = nullptr;
            if (m_token.kind == Token::Kind::Sign)
                for (const Binding& binding : bindings)
                    if (binding.sign == m_token.text)
                        found = &binding;
            if (!found || found->strength < weakest)
                return left;
            const Token sign = take();
            auto made = make(Expression::Kind::Binary, sign.place, std::string(sign.text));
            made->arguments.push_back({{}, std::move(left)});
            made->arguments.push_back({{}, binary(found->strength + 1)});
            left = std::move(made);
        }
    }

    ExpressionPtr expression()
    {
        const Deeper deeper(*this);
        auto first = binary(1);
        if (!m_token.is("?"))
            return first;
        auto made = make(Expression::Kind::Choice, take().place);
        made->arguments.push_back({{}, std::move(first)});
        made->arguments.push_back({{}, expression()});
        need(":");
        made->arguments.push_back({{}, expression()});
        return made;
    }

    // What ends a statement: a semicolon, or nothing where a value cannot go on: before a brace, a word or the next line.
    void end_of_statement()
    {
        if (pass(";") || m_token.is("}") || m_token.kind == Token::Kind::End || m_token.kind == Token::Kind::Name || m_token.place.line > m_last_line)
            return;
        wrong(std::format("';' or a new line is expected here, not {}", shown(m_token)));
    }

    Statement statement()
    {
        const Deeper deeper(*this);
        Statement made{};
        made.place = m_token.place;
        const std::string first = need_name("a statement");
        if (first == "if")
        {
            made.kind = Statement::Kind::If;
            made.condition = expression();
            made.body = statements();
            if (m_token.is_name("else"))
            {
                take();
                if (m_token.is_name("if"))
                    made.otherwise.push_back(statement());
                else
                    made.otherwise = statements();
            }
            return made;
        }
        if (first == "for")
        {
            made.kind = Statement::Kind::For;
            made.target = need_name("the name of the loop's number");
            if (need_name("'in'") != "in")
                wrong(made.place, "a loop is written as: for i in 0..4 { }");
            made.value = expression();
            need("..");
            made.end = expression();
            made.body = statements();
            return made;
        }

        if (first == "let")
        {
            made.kind = Statement::Kind::Let;
            made.target = need_name("the name of a value");
            need("=");
            made.value = expression();
        }
        else if (first == "return")
        {
            made.kind = Statement::Kind::Return;
            made.value = expression();
        }
        else if (m_token.is("("))
        {
            made.kind = Statement::Kind::Call;
            made.value = make(Expression::Kind::Call, made.place, first);
            made.value->arguments = arguments();
            if (m_token.is_name("when"))
            {
                take();
                made.condition = expression();
            }
        }
        else
        {
            made.kind = Statement::Kind::Assign;
            made.target = first;
            if (m_token.kind != Token::Kind::Sign ||
                !(m_token.text == "=" || m_token.text == "+=" || m_token.text == "-=" || m_token.text == "*=" || m_token.text == "/="))
                wrong(std::format("'=' or '(' is expected after '{}', not {}", first, shown(m_token)));
            made.sign = take().text;
            made.value = expression();
        }
        end_of_statement();
        return made;
    }

    Statements statements()
    {
        Statements all;
        need("{");
        while (!m_token.is("}"))
        {
            if (m_token.kind == Token::Kind::End)
                wrong("'}' is expected before the end of the file");
            if (pass(";"))
                continue;
            try
            {
                all.push_back(statement());
            }
            catch (const Lost&)
            {
                find_way();
            }
        }
        take();
        return all;
    }

    // Whether a block of this kind holds statements: the stages of an effect.
    static bool is_stage(const std::string_view kind)
    {
        return kind.starts_with("system.") || kind.starts_with("emitter.") || kind.starts_with("particle.") || kind.starts_with("agent.") ||
            kind.starts_with("cell.") || kind == "stage" || kind == "on" || kind == "signal";
    }

    Block block()
    {
        const Deeper deeper(*this);
        Block made;
        made.place = m_token.place;
        made.kind = need_name("a block");
        while (m_token.kind == Token::Kind::Name || m_token.kind == Token::Kind::Text)
            made.name += (made.name.empty() ? "" : " ") + std::string(take().text);
        // emitter smoke like library/fluids.effect/gas
        while (made.name.contains(" like ") && (m_token.is("/") || m_token.is(".") || m_token.kind == Token::Kind::Name))
            made.name += take().text;
        // stage relax (repeat = 4) { ... }
        if (m_token.is("("))
            for (Argument& argument : arguments())
                made.properties.push_back({std::move(argument.name), made.place, std::move(argument.value)});
        if (is_stage(made.kind))
        {
            made.statements = statements();
            return made;
        }

        need("{");
        while (!m_token.is("}"))
        {
            if (m_token.kind == Token::Kind::End)
                wrong("'}' is expected before the end of the file");
            if (pass(";"))
                continue;
            try
            {
                if (m_token.kind == Token::Kind::Name && m_ahead.is("="))
                {
                    Property& property = made.properties.emplace_back();
                    property.place = m_token.place;
                    property.name = take().text;
                    take();
                    property.value = expression();
                    end_of_statement();
                }
                else
                    made.blocks.push_back(block());
            }
            catch (const Lost&)
            {
                find_way();
                std::erase_if(made.properties, [](const Property& p) { return !p.value; });
            }
        }
        take();
        return made;
    }

    Input input()
    {
        Input made;
        made.place = m_token.place;
        made.type = need_name("a type");
        made.name = need_name("the name of an input");
        if (!pass("="))
            return made;
        if (made.type != "symbol")
        {
            made.value = expression();
            return made;
        }
        do
            made.symbols.push_back(need_name("a symbol"));
        while (pass("|"));
        return made;
    }

    Module module()
    {
        Module made;
        made.file = *m_file;
        made.place = m_token.place;
        made.name = need_name("the name of a module");
        need("{");
        while (!m_token.is("}"))
        {
            const Place place = m_token.place;
            const std::string what = need_name("'input', 'stages' or 'code'");
            if (what == "input")
            {
                made.inputs.push_back(input());
                end_of_statement();
            }
            else if (what == "stages")
            {
                do
                    made.stages.push_back(need_name("a stage"));
                while (pass(","));
                end_of_statement();
            }
            else if (what == "code")
                made.code = statements();
            else
                wrong(place, std::format("a module has no '{}'", what));
        }
        take();
        return made;
    }

    Function function()
    {
        Function made;
        made.file = *m_file;
        made.place = m_token.place;
        made.name = need_name("the name of a function");
        need("(");
        if (!pass(")"))
        {
            do
                made.inputs.push_back(input());
            while (pass(","));
            need(")");
        }
        made.code = statements();
        return made;
    }

public:
    Parser(const std::string_view name, const std::string_view text, std::vector<Problem>& problems)
        : m_file(std::make_shared<const std::string>(name)), m_lexer(text, m_file.get()), m_problems(problems)
    {
        m_token = m_lexer.next();
        m_ahead = m_lexer.next();
    }

    SourceFile file()
    {
        SourceFile made;
        made.name = *m_file;
        made.path = m_file;
        while (m_token.kind != Token::Kind::End)
        {
            m_depth = 0;
            try
            {
                if (m_token.is_name("use"))
                {
                    take();
                    if (m_token.kind != Token::Kind::Text)
                        wrong("the name of a file is expected here, in quotes");
                    made.uses.emplace_back(take().text);
                    pass(";");
                }
                else if (m_token.is_name("module"))
                {
                    take();
                    made.modules.push_back(module());
                }
                else if (m_token.is_name("function"))
                {
                    take();
                    made.functions.push_back(function());
                }
                else if (m_token.is_name("effect"))
                    made.effects.push_back(block());
                else if (m_token.is_name("channel"))
                    made.channels.push_back(block());
                else if (m_token.is_name("kind"))
                    made.kinds.push_back(block());
                else
                    wrong(std::format("'effect', 'channel', 'kind', 'module', 'function' or 'use' is expected here, not {}", shown(m_token)));
            }
            catch (const Lost&)
            {
                find_way();
                if (m_token.is("}"))
                    take();
            }
        }
        return made;
    }
};
} // namespace

SourceFile parse(const std::string_view name, const std::string_view text, std::vector<Problem>& problems)
{
    return Parser(name, text, problems).file();
}
} // namespace effects
