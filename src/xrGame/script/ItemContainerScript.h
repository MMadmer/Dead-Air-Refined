// Copyright (c) 2026 Grizzly
// Released under the MIT licence, see License.txt

#pragma once

#include "xrScriptEngine/script_space_forward.hpp"

class CScriptGameObject;

// What scripts do with items that hold items (docs/dead-air/CONTAINERS.md, "Scripts"): functions of `game_object`. One
// that is no item holds nothing and lies in nothing.
namespace ItemContainerScript
{
bool is_container(CScriptGameObject* container);
bool can_hold(CScriptGameObject* container, CScriptGameObject* item);
bool put_inside(CScriptGameObject* container, CScriptGameObject* item);
bool take_out(CScriptGameObject* container, CScriptGameObject* item);
void iterate_contents(CScriptGameObject* container, luabind::functor<bool> visitor); // true from the visitor ends it
u32 contents_count(CScriptGameObject* container);
CScriptGameObject* container_of(CScriptGameObject* item); // nullptr: it lies in none
float shielded_radiation(CScriptGameObject* artefact); // what comes of it through the walls of the containers it lies in
} // namespace ItemContainerScript
