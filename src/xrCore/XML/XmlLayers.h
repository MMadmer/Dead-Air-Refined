// Copyright (c) 2026 Grizzly
// Released under the MIT licence, see License.txt

#pragma once

#include "XmlTree.h"

// A layout of the game exists three times: the game's own, ours in its place and the one of a mod, which was made of the
// game's. What the mod added there and what it changed lies over ours, so neither hides the other.
//
// Ours says of itself in its root how it lies under a mod:
//   under_mods="whole"   one window: where both have changed the same, the later file is right as a whole
//   under_mods="nodes"   things that have nothing to do with one another: each is judged for itself
//   script="name"        the window of this script: when a mod's script is read in its place, so is a layout of the mod
namespace XmlLayers
{
enum class Kind : u8
{
    Plain, // not ours, or ours that hides a mod's as any file does
    Whole,
    Nodes,
};

Kind kind_of(const XmlTree& layout);

// The script the window of a layout belongs to, or null.
pcstr script_of(const XmlTree& layout);

// Whether two elements say the same; comments and the order of attributes say nothing.
bool same(const XmlNode& a, const XmlNode& b);

// Lays over `ours` what `mod` has and `game` has not. `later`: the mod's file comes after ours.
// False when the window is the mod's as a whole; `ours` is half changed then.
bool lay(XmlTree& ours, const XmlTree& game, const XmlTree& mod, bool later);

// A window may be asked for an element its layout has not: a script of ours over a layout of a mod's, or the other way
// round. Takes the element, or as much of the way to it as is missing, from the version beneath. False when nothing was
// taken.
bool take(XmlTree& window, pcstr path);
} // namespace XmlLayers
