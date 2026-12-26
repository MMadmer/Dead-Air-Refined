// Copyright (c) 2026 Grizzly
// Released under the MIT licence, see License.txt
//
// What an effect's text says, before anything is known of its meaning (docs/dead-air/EFFECTS.md, "The language").
#pragma once

#include "xrCore/xrCore.h"

#include <memory>
#include <string>
#include <string_view>
#include <vector>

namespace effects
{
// Where something stands in a file, for what is told about it.
struct Place
{
    u32 line = 0;
    u32 column = 0;
    const std::string* file = nullptr; // SourceFile::path, there for as long as what was read
};

struct Problem
{
    std::string file;
    Place place;
    std::string text;
    bool warning = false;
};
// "file(line,column): error: text"
std::string to_text(const Problem& problem);

struct Expression;
using ExpressionPtr = std::unique_ptr<Expression>;

struct Argument
{
    std::string name; // empty for one given by its place
    ExpressionPtr value;
};

struct Expression
{
    enum class Kind : u8
    {
        Number, // `number`, `whole` when it was written without a point
        Truth,  // `number` is 0 or 1
        Text,   // `text`
        Name,   // `text`, with its points: particle.position.x
        Vector, // `arguments`, two to four
        Unary,  // `text` is - or !
        Binary, // `text` is the sign
        Choice, // a ? b : c
        Call,   // `text` names the function
        Member, // `text` of the first argument: (a + b).xy
        Curve,  // `text` is how it goes between its keys; the first argument is where it is read, `keys` follow
    };
    struct Key
    {
        float at;
        ExpressionPtr value;
    };

    Kind kind;
    bool whole = false;
    Place place;
    double number = 0;
    std::string text;
    std::vector<Argument> arguments;
    std::vector<Key> keys;
};

struct Statement;
using Statements = std::vector<Statement>;

struct Statement
{
    enum class Kind : u8
    {
        Let,    // let `target` = `value`
        Assign, // `target` `sign` `value`; the sign is =, +=, -=, *= or /=
        Call,   // `value` is the call; `condition` when it has a `when`
        If,     // `condition`, `body`, `otherwise`
        For,    // `target` from `value` up to `end`, `body`
        Return, // `value`
    };

    Kind kind;
    Place place;
    std::string target;
    std::string sign;
    ExpressionPtr value;
    ExpressionPtr end;
    ExpressionPtr condition;
    Statements body;
    Statements otherwise;
};

struct Property
{
    std::string name;
    Place place;
    ExpressionPtr value;
};

// A part of an effect in braces: what it is, its own name, its properties, its statements and the parts within it.
struct Block
{
    std::string kind;
    std::string name;
    Place place;
    std::vector<Property> properties;
    Statements statements;
    std::vector<Block> blocks;

    const Property* find(std::string_view property) const;
};

struct Input
{
    std::string type; // float, vec3, ..., or symbol
    std::string name;
    Place place;
    ExpressionPtr value;              // the default
    std::vector<std::string> symbols; // of a symbol: what it may be, the default first
};

struct Module
{
    std::string name;
    std::string file;
    Place place;
    std::vector<std::string> stages; // where it may stand; empty for anywhere
    std::vector<Input> inputs;
    Statements code;
};

struct Function
{
    std::string name;
    std::string file;
    Place place;
    std::vector<Input> inputs;
    Statements code;
};

struct SourceFile
{
    std::string name;
    std::shared_ptr<const std::string> path; // the name for the places
    std::vector<std::string> uses; // of effects this one is made after, and of files of modules
    std::vector<Module> modules;
    std::vector<Function> functions;
    std::vector<Block> effects;
    std::vector<Block> channels; // of the whole world: what may be told to every effect
    std::vector<Block> kinds;    // limits that effects of a kind have in common
};

// Reads a whole file. What is wrong goes to `problems`; the rest of the file is read on, so one reading tells all of it.
SourceFile parse(std::string_view name, std::string_view text, std::vector<Problem>& problems);
} // namespace effects
