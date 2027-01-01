// Copyright (c) 2026 Grizzly
// Released under the MIT licence, see License.txt
#pragma once

#include "base/ModApi.h"
#include "object/attached_visuals.h"

#include <functional>
#include <optional>
#include <string>
#include <string_view>

namespace ModApi
{
// xms.visuals: models of a module on the bones of an object (object/attached_visuals.h).
extern const Part visuals;
} // namespace ModApi

namespace ModVisuals
{
// Where a model stands from its bone, out of the table { pos = { x, y, z }, rot = { h, p, b }, scale = n, shadow = false } at
// that place of the stack; no table is no change. What is wrong is told and left out.
void ReadPlace(lua_State* L, int at, AttachedVisuals::Look& look, const std::function<void(std::string_view)>& wrong);

// The name of a model as the files have it; nothing for one that leads out of the folder of the models.
std::optional<std::string> ModelName(std::string_view name);
} // namespace ModVisuals
