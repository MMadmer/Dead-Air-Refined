// Copyright (c) 2026 Grizzly
// Released under the MIT licence, see License.txt
//
// A program ready to run for a page: machine code where the processor has AVX2, the interpreter's work otherwise. Both
// give the same numbers.
#pragma once

#include "Interpreter.h"
#include "xrEffects/Program/Functions.h"
#include "xrEffects/Program/Program.h"

#include "Common/Noncopyable.hpp"

#include <memory>
#include <span>

namespace effects
{
// One page's turn.
struct Turn
{
    float* attributes;     // column after column, each `lanes of a page` numbers
    // Of a particle's page: the effect's own numbers, `instance_lanes` apart. Those of the ones that are met are a number for each
    // lane; a program that reads them runs for so many lanes at the most.
    const float* instance;
    const float* constants;
    const float* tables;
    float* results = nullptr; // of a program whose results stand apart
    const World* world = nullptr;
    Teller* teller = nullptr;
    const Holder* holder = nullptr;
    const Cells* grids = nullptr;
    u32 lanes = 0; // how many of the page are in use
};

class Runner : private Noncopyable
{
public:
    struct Native;

private:
    struct Call
    {
        u32 function;
        u32 first_argument; // of m_call_columns: the asked, the arguments, then the answers
        u32 arguments;
        u32 answers;
    };
    // The steps between two questions.
    struct Part
    {
        u32 first_work, end_work;
        const void* code; // void (*)(const NativeFrame*)
    };

    std::shared_ptr<const Recipe> m_recipe;
    u32 m_page_lanes;
    std::vector<Work> m_works;
    struct Leaf
    {
        u16 column;
        u32 place; // of a constant its number, of an input its slot
    };
    std::vector<Leaf> m_constants, m_inputs, m_told, m_lanes;
    std::vector<Program::Write> m_writes; // slots and columns
    std::vector<Part> m_parts;
    std::vector<Call> m_calls;
    std::vector<u32> m_call_columns;
    u32 m_columns = 0; // numbers of the thread's room it needs, in columns
    u32 m_attributes = 0;
    u32 m_alive = no_node; // the column of who lives on
    bool m_mortal;         // whether any may die
    bool m_apart;
    std::shared_ptr<Native> m_native;

    void plan(const Program& program);

public:
    // `page_lanes_`: 64 for particles, 8 for instances. `native` false keeps to the interpreter, for the tests.
    Runner(const Program& program, u32 page_lanes_, bool native = true);
    ~Runner();
    // The runner of a program; programs that are the same but for their numbers have one.
    static std::shared_ptr<const Runner> of(const Program& program, u32 page_lanes_);

    bool is_native() const { return m_native != nullptr; }
    // Who lives on, a bit each; all of the turn's when nobody dies.
    u64 run(const Turn& turn) const;
};

// Whether the processor runs machine code of effects.
bool has_native();
} // namespace effects
