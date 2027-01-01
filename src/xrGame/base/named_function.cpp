// Copyright (c) 2026 Grizzly
// Released under the MIT licence, see License.txt

#include "pch_script.h"
#include "base/named_function.h"

#include "xrScriptEngine/script_engine.hpp"

#include <set>
#include <string>

void tell_missing_function(const pcstr function, const pcstr asked_by)
{
    static std::set<std::string> told;
    if (told.emplace(function).second)
        Msg("! The scripts have no function [%s] that %s calls", function, asked_by);
}

void call_named_function(const pcstr function, const pcstr asked_by)
{
    luabind::functor<void> named;
    if (GEnv.ScriptEngine->functor(function, named))
        named();
    else
        tell_missing_function(function, asked_by);
}
