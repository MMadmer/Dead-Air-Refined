// Copyright (c) 2026 Grizzly
// Released under the MIT licence, see License.txt
//
// Which offset of its HUD section moves the hands as the item comes up to the eye.
#pragma once

#include "xrCore/xrCore.h"

namespace hands_offset
{
enum : u8
{
    none,
    aim,
    launcher,
    scope, // of the first place the weapon has for a scope; those of the other places follow
};
constexpr u8 scopes = 6;

// A place past the last has the offset of the aim.
constexpr u8 of_scope(size_t place) { return place < scopes ? u8(scope + place) : u8(aim); }
} // namespace hands_offset
