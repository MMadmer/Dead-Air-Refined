// Copyright (c) 2026 Grizzly
// Released under the MIT licence, see License.txt
//
// The flags scripts raise over a mutant, for the word `flag:<name>` in its skills (skills.h): a script sets one when it
// likes, the choice only looks. In memory alone: one that comes back to the level has none.
#pragma once

#include <string_view>

class BrainFlags
{
public:
    static constexpr size_t most = 32, longest_name = 64;

    // A word that can stand in a row: letters, digits, "_", "-" and ".".
    [[nodiscard]] static bool names(std::string_view name);

    // False: it is no name of a flag, or there are as many as there may be.
    bool set(pcstr name, bool raised);
    [[nodiscard]] bool raised(const shared_str& name) const;

private:
    xr_vector<shared_str> m_raised;
};
