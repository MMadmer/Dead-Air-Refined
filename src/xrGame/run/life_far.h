// Copyright (c) 2026 Grizzly
// Released under the MIT licence, see License.txt
//
// Between the life and the stage of those who are far away (docs/dead-air/EFFECTS.md, "Life beyond the online radius"):
// the stage is given its source (alife/far_reader.h), and is told every frame where the player is and which torches and
// camp fires of the level burn.
#pragma once

namespace FarLifeGame
{
// The level goes.
void Leave();
// Every frame. The first one in which there is something to read begins it.
void Tell();
} // namespace FarLifeGame
