// Copyright (c) 2026 Grizzly
// Released under the MIT licence, see License.txt
//
// The macros of the engine's shaders and the permutations a release brings compiled, by the one list of them
// (gvk_shader_options.inl).
#pragma once

#include "gvk_shader_permutation.h"

#include <cstdint>
#include <string>
#include <string_view>
#include <vector>

namespace gvk::shader
{
enum class Option : uint32_t
{
#define GVK_SETTING(id, ...) id,
#define GVK_NUMBER(id, ...) id,
#define GVK_SWITCH(id, ...) id,
#define GVK_PASS(id, ...) id,
#define GVK_NATIVE(id, ...) id,
#define GVK_DEVICE(id, ...) id,
#include "gvk_shader_options.inl"
    Count,
};

// Adds the macros every engine shader has.
void AddConstants(std::vector<Definition>& defines);
// Adds the macros of a value by its place in the option's list; past its end the last one's.
void AddOption(std::vector<Definition>& defines, Option option, uint32_t value);
// Adds a GVK_NUMBER's macro, whatever the number.
void AddNumber(std::vector<Definition>& defines, Option option, uint32_t number);
// Whether one of the files names a macro of the option: a shader none of whose files does is the same at its every value.
bool ReadsOption(const Closure& files, Option option);

struct DeclaredPermutation
{
    std::vector<Definition> defines;
    uint32_t waveLanes = 0;
};

// The permutations of a file a release brings: every preset and every preset with one setting changed, each with all that
// a pass adds to such a file and every kind of graphics card. Only what the file reads is told apart. Empty for a file no
// pass of this renderer draws with.
std::vector<DeclaredPermutation> DeclaredPermutations(Sources& sources, const std::string& path, std::string_view source,
    bool native);

// What is wrong with the list itself: a preset that names no setting or no value of one. Empty when nothing is.
std::string OptionsFault();
} // namespace gvk::shader
