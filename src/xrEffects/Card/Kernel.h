// Copyright (c) 2026 Grizzly
// Released under the MIT licence, see License.txt
//
// The video card's code of an emitter, as SPIR-V.
#pragma once

#include "Ledger.h"

#include "xrEffects/Effect/Effect.h"

#include <vector>

namespace effects::card
{
// Who is born of an event of an emitter.
struct Listener
{
    u32 emitter, handler; // of the effect, of the emitter
    u32 event;            // of the one that is heard
};
std::vector<Listener> listeners_of(const Effect& effect, u32 emitter);

// Where the numbers of a cell lie: some have a second column for the passes that change what they read of others, and two
// halves that such passes turn together share a word.
struct CellColumns
{
    struct Of
    {
        u32 column, other;    // the same when there is only one
        u32 half = 0;         // 1 is the lower one of a word, 2 the upper, 0 when it has all of it
        u32 partner = no_slot; // the slot of the other half
    };
    std::vector<Of> of; // each slot
    u32 count = 0;

    explicit CellColumns(const Emitter& grid);
};
// The columns of a particle, or of a cell.
u32 columns_of(const Emitter& emitter);
// Whether a doubled number of a cell is in its other column after so many stages of a tick.
bool is_turned(const Emitter& grid, u32 place, u32 stages);
// Where the row of an emitter's grid is, words behind the numbers of the instance.
u32 grid_row(const Effect& effect, u32 emitter);

// The states of the crowds as a round begins.
std::vector<u32> make_beginning();
// The living go through a tick, then the spawners' newborn take the free places.
std::vector<u32> make_life(const Effect& effect, u32 emitter);
// Who is born of an event takes the free places.
std::vector<u32> make_birth(const Effect& effect, u32 emitter, u32 handler);
// All cells of a grid are born.
std::vector<u32> make_cells(const Effect& effect, u32 emitter);
// A stage: one more pass over the living.
std::vector<u32> make_stage(const Effect& effect, u32 emitter, u32 stage);
// Before a stage that meets others these are sorted by their cells: the table is emptied, the others are counted, each block
// of cells learns where its rows begin, and the others put what is read of them into their rows.
std::vector<u32> make_emptying();
std::vector<u32> make_counting(const Effect& effect, const Stage& stage);
std::vector<u32> make_summing();
std::vector<u32> make_placing(const Effect& effect, const Stage& stage);
// Words of a row.
u32 row_words(const Effect& effect, const Stage& stage);
// Records of those that are seen.
std::vector<u32> make_look(const Effect& effect, u32 emitter, u32 renderer);
// By how far the particles are.
bool is_sorted(const Renderer& renderer);
} // namespace effects::card
