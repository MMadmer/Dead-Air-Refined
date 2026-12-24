// Copyright (c) 2026 Grizzly
// Released under the MIT licence, see License.txt
//
// The sound engine without a device: a scene written as text plays through the engine's own emitters, voices and mixer
// into a recording (docs/dead-air/SOUND.md, "The check without a device").
#pragma once

#include "SoundMeter.h"

class CSoundManager;
class CSound_stats;

namespace sound_check
{
struct Cost
{
    double engine_ms{}, mixer_ms{}; // of the processor for a second of sound
    double longest_ms{};            // an update of the engine, the first half second apart
    unsigned rays{};                // in a second
    unsigned voices{};              // the most that sounded at once
};

// Where the scenes find their sounds, when the game's files are not there: every .ogg of the folder by its name.
void use_sounds_of(const char* folder);
// Where the game's tables of the mix and of the rules are, for the scenes that ask for them; without it they are those
// of the game whose files are mounted.
void use_tables_of(const char* folder);
bool read_game_tables(CSoundManager& manager);

// `output` overrides the scene's own when it is not empty: headphones, stereo, quad, 5.1 or 7.1.
bool play(const char* scene, Recording& recording, Cost& cost, const std::string& output = {});
// The same scene on the system's device and in its own time, mixed by the thread that mixes the game.
bool listen(const char* scene, CSound_stats& stats);
// What the scene expects of the recording and does not find, a line each.
std::vector<std::string> unmet(const char* scene, const Recording& recording, const Measurement& measurement);
} // namespace sound_check
