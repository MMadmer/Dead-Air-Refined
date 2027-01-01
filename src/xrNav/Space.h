// Copyright (c) 2026 Grizzly
// Released under the MIT licence, see License.txt
//
// Where a creature finds its way: the nodes of a level for what walks. Every space numbers its places by itself and is
// asked for a whole way, never once a place.
#pragma once

#include "Service.h"

#include "xrCore/Tuning.h"

#include <memory>

namespace Nav
{
struct Query
{
    u32 from;
    u32 to;
    u32 links{}; // the kinds of a level's links it may go by, a bit each; without them it goes by neighbours alone
};

// configs\engine\ground_ways.ltx. The nodes of a slice are held by a table of 64 K.
struct GroundWays
{
    u32 slice, plans;

    void Read(const Tuning::Section& in)
    {
        in(slice, "slice", 1024, 65500);
        in(plans, "plans", 1);
    }
};
inline const Tuning::Table<GroundWays> g_ground_ways{"engine_ground_ways"};

// The search for a way however far it leads, a slice after the other: no frame waits for a long one. Who asks keeps it.
class Search
{
public:
    virtual ~Search() = default;
    virtual void begin(const Query& query) = 0;
    // On any worker, with the same places closed as before. `from` is where the creature is by now, for it goes on
    // meanwhile. What is looked at is taken from `visits`; with More nothing is left of them. `way` gets the places from the
    // first to the last, both among them, and is left as it was when none leads there.
    virtual Outcome go_on(u32 from, u32& visits, xr_vector<u32>& way) = 0;
};

class Space
{
public:
    virtual ~Space() = default;
    // At once: a goal it takes more visits to come to is none. Asked from any worker, several at a time.
    virtual bool search(const Query& query, u32 visits, xr_vector<u32>& way) const = 0;
    virtual std::unique_ptr<Search> make_search() const = 0;
};
} // namespace Nav
