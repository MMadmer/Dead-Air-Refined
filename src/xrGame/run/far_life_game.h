// Copyright (c) 2026 Grizzly
// Released under the MIT licence, see License.txt
//
// Between the simulation and the stage of those who are far away (docs/dead-air/EFFECTS.md, "Life beyond the online radius"):
// what the simulation and the tables of the scripts say of them is read here, and the torches and camp fires of the level
// are told as they burn.
#pragma once

namespace FarLifeGame
{
// The level goes.
void Leave();
// Every frame. The first one in which there is something to read begins it.
void Tell();
} // namespace FarLifeGame
