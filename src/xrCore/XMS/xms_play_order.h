// Copyright (c) 2026 Grizzly
// Released under the MIT licence, see License.txt

#pragma once

// The order a list of music plays in, as the player hears it across runs of the game (MODDING.md, "Screens and
// music"): shuffled - every track of the list once before any plays again, a new order each pass, the pass's last
// track never the next one's first - or in the order written, going on after the track that played last. Where each
// list stands is kept in the player's data, so a game started again goes on where the last run stopped.

namespace XMS
{
struct OrderTrack
{
    xr_string name;
    float weight{1.f}; // a shuffled pass draws the heavier tracks earlier; 0 never plays
};

// The index in `tracks` of the track to play next in the list `key`, and that track noted as played. A list whose
// tracks changed keeps what of it has played. `size_t(-1)` when no track may play. Safe on any thread.
XRCORE_API size_t NextInOrder(pcstr key, const xr_vector<OrderTrack>& tracks, bool in_order);
} // namespace XMS
