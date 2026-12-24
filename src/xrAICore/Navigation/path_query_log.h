// Copyright (c) 2026 Grizzly
// Released under the MIT licence, see License.txt
//
// The searches for a way over the ground of a level as a game asked for them. While the log is on they are taken down
// whole, over all the slices of a long one, with their answers; saved, they are asked again of changed code, which has to
// answer the same (GrizzlyTests, nav_bench.replay).
#pragma once

#include "xrNav/Space.h"

#include <atomic>

class CLevelGraph;

namespace PathQueryLog
{
enum class Answer : u16
{
    Found,
    Apart, // the pieces of the ground say that nothing leads there
    NoWay, // everything that is to be reached was seen
    NoPlan, // no way over the pieces with what is closed
    GivenUp, // it might see no more nodes, or was led astray too often
};

// As it stands in the file.
struct Query
{
    u32 start, goal;
    u32 closed; // the hash of the nodes the search might not use, 0 when it might use all
    u32 path; // the hash of the way, 0 when there was none
    u32 visited; // by all its parts
    u32 microseconds;
    u16 visited_limit; // of a search at once, 0 of one for a whole way
    u16 links; // the kinds of links it went by
    Answer answer;
    u8 slices;
    bool moved; // the creature had gone on or other nodes were closed before it ended: asked again, it is another one
};
static_assert(sizeof(Query) == 32);

// The file: the header, the queries, the oldest first, and every set of closed nodes as { hash, count, ids }.
struct Header
{
    static constexpr u32 Magic = 0x51504147; // GAPQ
    static constexpr u32 Version = 2;

    u32 magic, version;
    u32 vertex_count;
    u32 queries, closed_sets;
    char level[44];
};
static_assert(sizeof(Header) == 64);

// The newest queries are kept.
inline constexpr u32 Capacity = 1 << 16;

extern std::atomic<bool> g_on;

inline bool is_on() { return g_on.load(std::memory_order_relaxed); }
void start(pcstr level_name);
// Saves what the log took down to $logs$, path_queries_<level>.bin. The end of the level does it too.
void stop();

u32 hash_of(const xr_vector<u32>& ids); // never 0

// A search as it is taken down. While the log is off it costs nothing.
class Record
{
    Query m_query{};
    bool m_on{};

    // Returns when the slice begins.
    u64 begin_slice(const CLevelGraph& graph, u32 from);
    void end_slice(u64 begun);

public:
    // `visits` is what a search at once may see, 0 for one for a whole way.
    void begin(const Nav::Query& query, u32 visits);
    template <typename F>
    Nav::Outcome slice(const CLevelGraph& graph, u32 from, const F& run)
    {
        if (!m_on)
            return run();
        const u64 begun = begin_slice(graph, from);
        const Nav::Outcome outcome = run();
        end_slice(begun);
        return outcome;
    }
    void saw(u32 nodes) { m_query.visited += nodes; }
    // The path is null when there was none.
    void end(const CLevelGraph& graph, Answer answer, const xr_vector<u32>* path);
};
} // namespace PathQueryLog
