// Copyright (c) 2026 Grizzly
// Released under the MIT licence, see License.txt

#pragma once

#include "xrScriptEngine/script_engine.hpp"
#include "sight_manager_space.h"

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

// A look at an object is given by the object itself, never by the number of the type.
inline bool script_sight_known(pcstr method, SightManager::ESightType sight_type)
{
    using namespace SightManager;
    return script_value_known(method, sight_type,
        { eSightTypeCurrentDirection, eSightTypePathDirection, eSightTypeDirection, eSightTypePosition, eSightTypeCover,
            eSightTypeSearch, eSightTypeCoverLookOver, eSightTypeFirePosition, eSightTypeAnimationDirection });
}
