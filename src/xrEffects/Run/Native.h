// Copyright (c) 2026 Grizzly
// Released under the MIT licence, see License.txt
#pragma once

#include "xrEffects/Program/Program.h"

#include <memory>
#include <vector>

namespace effects
{
// What a piece of machine code is given.
struct NativeFrame
{
    float* attributes;
    const float* instance;
    const float* constants;
    const float* tables;
    float* results; // where the writes of a program go whose results stand apart
    float* room;    // columns of values that live from piece to piece, then a place for spilled registers
    u64 bytes;      // of a column in use
    u64 alive;      // a bit for each lane
    u8 kept[160]; // the registers a function has to leave as they were
};
using NativeCode = void (*)(NativeFrame*);

// Pages of code: written, then closed to writing and opened to running.
class CodeMemory
{
    void* m_pages = nullptr;
    size_t m_bytes = 0;

public:
    explicit CodeMemory(const std::vector<u8>& code);
    ~CodeMemory();
    CodeMemory(const CodeMemory&) = delete;
    CodeMemory& operator=(const CodeMemory&) = delete;
    const u8* begin() const { return static_cast<const u8*>(m_pages); }
};

// The machine code of a program between its questions to the world. A value of one piece that another reads, and what a
// question is asked with and answers, has a column of the room.
struct NativeProgram
{
    std::vector<NativeCode> pieces;
    std::vector<u32> column_of; // of a step, no_node when it has none
    u32 columns = 0;
    u32 spilled = 0; // registers there is room for, after the columns
    std::unique_ptr<CodeMemory> memory;
};
NativeProgram write_native(const Program& program, u32 lanes_of_page);
} // namespace effects
