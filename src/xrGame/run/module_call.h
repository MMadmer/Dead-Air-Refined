// Copyright (c) 2026 Grizzly
// Released under the MIT licence, see License.txt
#pragma once

#include <string_view>

struct lua_State;

// A function of a module's script that its manifest names, "<script>.<function>" (XMS::NamesFunction): a console command, an
// action of the player's. The script is loaded on first use; whatever goes wrong is an answer, never the end of the game.
namespace ModuleCall
{
struct Answer
{
    bool done{};
    xr_string text; // done: what the function returned, if that is a text or a number; otherwise why it was not done
};

// `give` pushes what the function is called with and says how many values that is.
Answer Run(const xr_string& function, int (*give)(lua_State*, const void*), const void* given);

template <typename Give>
Answer Run(const xr_string& function, const Give& give)
{
    return Run(
        function, [](lua_State* L, const void* given) { return (*static_cast<const Give*>(given))(L); }, &give);
}

// The page of the game's texts. A module's text is UTF-8 unless it was written in that page, which is passed as it is.
xr_string PageText(std::string_view text);

// One log line per line of the text, each with `prefix` in front.
void LogLines(pcstr prefix, std::string_view text);
} // namespace ModuleCall
