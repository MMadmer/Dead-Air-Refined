// Copyright (c) 2026 Grizzly
// Released under the MIT licence, see License.txt

#pragma once

#include "parts/object_kind.h"

// The kinds as scripts see them: a class under the name of each, with these bases and a constructor for the factory of
// class_registrator.script.
template <typename Bases, typename... Kinds>
void register_kinds(lua_State* luaState)
{
    (luabind::module(luaState)[luabind::class_<Kinds, Bases>(Kinds::kind_name).def(luabind::constructor<>())], ...);
}
