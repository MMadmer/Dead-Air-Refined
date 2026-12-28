// Copyright (c) 2026 Grizzly
// Released under the MIT licence, see License.txt

#pragma once

class IReader;

// A script of the port that only shows the same in another way says so in its first line and gives way to the one of a
// mod, which knows more than the game's, wherever the mod's archive stands.
namespace ModScript
{
// By the full name; null where there is none. `gave_way`: whether ours was there and the mod's is opened.
IReader* open(pcstr full_name, bool* gave_way = nullptr);

// Whether the script that is read by this name is a mod's.
bool is_read(pcstr full_name);
} // namespace ModScript
