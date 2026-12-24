// Copyright (c) 2026 Grizzly
// Released under the MIT licence, see License.txt

#pragma once

#include <string>

// Every sound of a game, or those with `part` in their names, as the player hears it: played by the engine beside him, at
// the distance it begins to get quieter from and far away, and held to its rule. A row each, and how many of every rule
// are off it; 1 when any is.
int audit(const std::string& part, const std::string& share);
