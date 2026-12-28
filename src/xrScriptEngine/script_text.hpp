// Copyright (c) 2026 Grizzly
// Released under the MIT licence, see License.txt
//
// The text of the scripts' functions, compared by what it says (docs/dead-air/LIFE.md, 4): the digest of a
// function is made over its tokens and over those of everything it reaches by name, in its own script and in others.
// Comments, spaces, line ends and the rest of a script do not count.
#pragma once

#include "xrCore/xrCore.h"

#include <span>
#include <string_view>

namespace ScriptText
{
// The functions of one script as they stand in its text, before anything of it has run. Text that was cut, or that no
// parser would take, has no functions.
class Script
{
public:
    struct Function
    {
        xr_string name;            // "update", "se_smart_terrain:update"
        u32 line = 0;
        u64 own = 0;               // of its tokens alone, the names it reaches left as they are written
        xr_vector<xr_string> reaches; // names it reads that are no locals of its own: "is_on_the_same_level", "sim_board.general_squad_precondition"
        bool undecidable = false;  // defined twice, inside a condition, by loadstring, or over a local others change

        // A name of the file's own locals stands in `reaches` and `alias` with "local " before it.
        bool data = false;  // a value, not a function: what counts is the text that gives it
        bool local = false; // a local of the file, which no other script reaches
        xr_string alias;    // a value that is only another name of something: "alun_utils.trim"
    };

    Script(pcstr name, std::span<const char> text);

    [[nodiscard]] const Function* find(pcstr name) const;
    [[nodiscard]] std::span<const Function> functions() const { return m_functions; }
    [[nodiscard]] pcstr name() const { return m_name.c_str(); }

private:
    xr_string m_name;
    xr_vector<Function> m_functions;
    xr_map<xr_string, u32> m_index; // by Plain names
};

// The name by which two spellings of one function are compared: "terrain:update" and "terrain.update" are one.
[[nodiscard]] xr_string Plain(std::string_view name);

// All the scripts that were given to it, by name; the last text of a name counts.
class Library
{
public:
    void add(pcstr script, std::span<const char> text);
    // The digest of "<script>.<function>" over everything it reaches, down to what no script of the library defines; 0 when it
    // is undecidable or there is none. `reached` gets every function that went into it, the first being itself; of an
    // undecidable one the last is the one that cannot be told. At the names of `asked` (Plain) the way ends: they do not count.
    [[nodiscard]] u64 digest(pcstr function, xr_vector<xr_string>* reached = nullptr,
        const xr_set<xr_string>& asked = {}) const;
    [[nodiscard]] const Script* script(pcstr name) const;
    // "<script>.<function>" alone.
    [[nodiscard]] const Script::Function* function(pcstr name) const;

private:
    xr_map<xr_string, Script> m_scripts;
};

// The texts the engine has loaded into the game's machine, kept as they come (CScriptEngine) for the scripts that are named
// here before the first of them is read.
void Keep(std::span<const xr_string> scripts);
[[nodiscard]] const Library& Loaded();
void Loaded(pcstr script, std::span<const char> text); // by the loader
} // namespace ScriptText
