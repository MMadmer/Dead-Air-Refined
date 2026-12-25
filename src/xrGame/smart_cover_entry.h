// Copyright (c) 2026 Grizzly
// Released under the MIT licence, see License.txt

#pragma once

#include <optional>

#include "xrCore/_vector3d.h"
#include "xrScriptEngine/script_space.hpp"
#include "xrEngine/Feel_Touch.h"

namespace smart_cover::detail
{
// A table of a smart cover's description. What it should hold and does not is named in the log with the place of the
// table, and the answer is empty.
class entry final
{
    luabind::object m_table;
    shared_str m_name;
    xr_string m_place;

public:
    entry(luabind::object table, shared_str name, xr_string place);

    // The key the table stands under, null when that is a number.
    shared_str const& name() const { return (m_name); }
    xr_string const& place() const { return (m_place); }

    bool has(pcstr key) const;
    std::optional<float> number(pcstr key, float min_threshold = 0.f, float max_threshold = flt_max) const;
    std::optional<Fvector> vector(pcstr key) const;
    // A vector of the length of one: forward in place of one without a length.
    std::optional<Fvector> direction(pcstr key) const;
    // Null when there is none.
    shared_str string(pcstr key) const;
    std::optional<entry> table(pcstr key) const;

    // Every table and every string this one holds.
    xr_vector<entry> tables() const;
    xr_vector<shared_str> strings() const;

private:
    void lacks(pcstr kind, pcstr key) const;
};
} // namespace smart_cover::detail
