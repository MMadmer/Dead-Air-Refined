// Copyright (c) 2026 Grizzly
// Released under the MIT licence, see License.txt

#pragma once

#include "script_engine.hpp"

// Lua hands an enumeration over as a plain number. It is checked where the script gives it, so every switch behind that
// place is over the named values alone.
template <typename T>
bool script_value_known(pcstr method, T value, std::initializer_list<T> known)
{
    if (std::find(known.begin(), known.end(), value) != known.end())
        return true;

    GEnv.ScriptEngine->script_log(LuaMessageType::Error, "%s : there is no value %u", method, static_cast<u32>(value));
    return false;
}
