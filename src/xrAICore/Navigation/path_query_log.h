// Copyright (c) 2026 Grizzly
// Released under the MIT licence, see License.txt
//
// The searches for a path over the AI map as a game asked for them. While the log is on they are taken down with their
// answers; saved, they are asked again of changed code, which has to answer the same (GrizzlyTests, nav_bench.replay).
#pragma once

#include "xrAICore/Navigation/graph_engine_space.h"

#include <atomic>
#include <type_traits>

class CLevelGraph;

namespace PathQueryLog
{
// As it stands in the file.
struct Query
{
    u32 start, goal;
    u32 closed; // the hash of the nodes the search might not use, 0 when it might use all
    u32 path; // the hash of the answer, 0 when there was none
    u32 visited;
    u32 microseconds;
    float range;
    u16 visited_limit;
    u16 links; // the kinds of links it went by
};
static_assert(sizeof(Query) == 32);

// The file: the header, the queries, the oldest first, and every set of closed nodes as { hash, count, ids }.
struct Header
{
    static constexpr u32 Magic = 0x51504147; // GAPQ
    static constexpr u32 Version = 1;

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
// The path is null when there was none.
void add(const CLevelGraph& graph, Query query, const xr_vector<u32>* path);

// Runs a search, and takes it down when the log is on and it is one for a path over the AI map.
template <typename Graph, typename Parameters, typename Storage, typename Run>
bool watch(const Graph& graph, u32 start, u32 goal, const xr_vector<u32>* path, const Parameters& parameters, const Storage& storage, Run&& run)
{
    using namespace GraphEngineSpace;
    constexpr bool linked = std::is_same_v<Parameters, CLinkedPathParameters>;
    if constexpr (std::is_same_v<Graph, CLevelGraph> && (linked || std::is_same_v<Parameters, CBaseParameters>))
    {
        if (is_on() && path)
        {
            CTimer timer;
            timer.Start();
            const bool found = run();
            Query query{start, goal, 0, 0, storage.get_visited_node_count(), u32(timer.GetElapsed_ns() / 1000), parameters.max_range,
                u16(_min(parameters.max_visited_node_count, u32(u16(-1)))), 0};
            if constexpr (linked)
                query.links = u16(parameters.link_mask);
            add(graph, query, found ? path : nullptr);
            return found;
        }
    }
    return run();
}
} // namespace PathQueryLog
