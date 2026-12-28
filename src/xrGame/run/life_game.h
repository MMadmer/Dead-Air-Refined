// Copyright (c) 2026 Grizzly
// Released under the MIT licence, see License.txt
//
// The seat of the life in the frame (LIFE.md, 3): one background job at a time, its results carried out in small
// shares, a leap of time lived through, the state in the save.
#pragma once

#include "xrLife/Facts.h"
#include "xrLife/Intents.h"

namespace LifeGame
{
// The line of the frame, in Phase::Schedule after the scheduler.
void Run();

// The simulation ends, or another begins: a job that runs finishes into nothing.
void End();

// The clock of the game was moved forward (level.change_game_time) by so many milliseconds.
void Leaped(u64 milliseconds);

// ---- saves (run/save_extension_gameplay.cpp) ------------------------------------------------------------------------

struct Chunks
{
    std::span<const u8> zone, world, journal; // empty when the save has none
};
// Before the first Run after a load. Without chunks, or with ones that are no good, the life is made out of who is
// there.
void Loaded(const Chunks& chunks);
// What the writer's thread turns into the three chunks: an immutable state, what was not yet entered and not yet
// carried out.
struct Saved;
[[nodiscard]] std::shared_ptr<const Saved> Save();
// Chunk: the identifiers of save_extension_chunk_ids.h
bool Write(const Saved& saved, u32 chunk, xr_vector<u8>& payload);

// ---- tools ----------------------------------------------------------------------------------------------------------

// Lets so many days pass at once, in a developer's build.
void LetPass(u32 days);
struct Costs
{
    // Milliseconds, the mean of the last thousand frames; of the last job
    double facts = 0, apply = 0, scripts = 0, step = 0;
    u32 waiting = 0, jobs = 0;
};
[[nodiscard]] Costs Cost();
[[nodiscard]] xr_vector<u32> Awaited(); // the numbers of the intents that wait, sorted
void Record(pcstr file); // the facts from now on, to a file beside the log, and the world as it is; null ends it
} // namespace LifeGame
