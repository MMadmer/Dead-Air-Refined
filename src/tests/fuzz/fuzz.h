// Copyright (c) 2026 Grizzly
// Released under the MIT licence, see License.txt
//
// The readers of files that come from anywhere - an old mod, a module, a cut download - under any bytes. A reader may refuse
// a file, but never leaves its memory, never waits for good and never asks for more memory than the file is worth.
//
//     FUZZ(luadata)
//     {
//         XMS::LuaValue value;
//         xr_string error;
//         const std::string text = fuzz::text(bytes);
//         XMS::ReadLuaData(text.c_str(), text.size(), value, error);
//     }
//     SEEDS(luadata) { seeds.add("return { a = 1 }"); }
//
// A target is a line of base (readers of modules that link without the engine: GrizzlyFuzz) or of game (readers that need the whole
// engine: GrizzlyFuzzGame). The seeds are small whole files the search starts from. An input that once broke a reader lies
// in src/tests/corpus/<target>; the suite "corpus" of GrizzlyTests gives every target its seeds and its corpus in every
// build. tools/qa/fuzz.py runs the search.
#pragma once

#include "xrCore/xrCore.h"

#include <span>
#include <string>
#include <string_view>
#include <vector>

namespace fuzz
{
using Bytes = std::span<const u8>;

struct Seeds
{
    std::vector<std::vector<u8>> files;

    void add(Bytes bytes) { files.emplace_back(bytes.begin(), bytes.end()); }
    void add(std::string_view text) { add(Bytes(reinterpret_cast<const u8*>(text.data()), text.size())); }
    void add(const CMemoryWriter& file) { add(Bytes(file.pointer(), file.size())); }
    // A file of src/tests.
    void add_file(const char* name);
};

struct Target
{
    const char* name;
    void (*run)(Bytes bytes);
    void (*seed)(Seeds& seeds);
    Target* next;

    Target(const char* name, void (*run)(Bytes), void (*seed)(Seeds&));
};

const Target* first();
const Target* find(std::string_view name);
// False when the reader refused the file with a fatal error: an honest answer.
bool run(const Target& target, Bytes bytes);

// A text with the zero after it that the readers of texts ask for.
inline std::string text(Bytes bytes) { return {reinterpret_cast<const char*>(bytes.data()), bytes.size()}; }
struct Stream : IReader
{
    explicit Stream(Bytes bytes) : IReader(const_cast<u8*>(bytes.data()), bytes.size()) {}
};

// The game of a run: the file system starts over a folder of its own that holds one module, "foreign", and a level of it,
// "place". A path ends with a separator.
const std::string& game_folder();
const std::string& module_folder();
void write(const std::string& path, Bytes bytes);
} // namespace fuzz

#define FUZZ(name_) \
    static void fuzz_##name_(fuzz::Bytes bytes); \
    static void seeds_##name_(fuzz::Seeds& seeds); \
    static fuzz::Target target_##name_{#name_, &fuzz_##name_, &seeds_##name_}; \
    static void fuzz_##name_(fuzz::Bytes bytes)
#define SEEDS(name_) static void seeds_##name_(fuzz::Seeds& seeds)
