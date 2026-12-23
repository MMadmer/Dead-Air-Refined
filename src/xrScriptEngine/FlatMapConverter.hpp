// Copyright (c) 2026 Grizzly
// Released under the MIT licence, see License.txt

#pragma once

#include "script_space.hpp"

// A flat map keeps its keys and values apart: its iterator answers a pair of references, a type of its own no script
// knows. A script's loop (return_stl_iterator) gets the map's value_type instead, the class the export registers.
template <typename Key, typename Value>
struct luabind::default_converter<std::pair<const Key&, const Value&>>
{
    using type = default_converter;
    using is_native = std::false_type;
    enum { consumed_args = 0 };

    void to_lua(lua_State* L, const std::pair<const Key&, const Value&>& item) const
    {
        detail::push_to_lua(L, std::pair<Key, Value>(item));
    }
};
