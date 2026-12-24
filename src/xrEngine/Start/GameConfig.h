// Copyright (c) 2026 Grizzly
// Released under the MIT licence, see License.txt
//
// The configuration the game runs on: system.ltx, the engine's file and game.ltx with what the engine and the modules
// lay over them (pSettings, pSettingsGrizzly, pGameIni).
#pragma once

void ComposeGameConfig();
void DropGameConfig();

// Another value for a line of pSettings, in memory: for the tuning window. What was read of it already stays read.
void TuneGameConfig(pcstr section, pcstr key, pcstr value);
