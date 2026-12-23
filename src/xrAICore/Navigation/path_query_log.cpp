// Copyright (c) 2026 Grizzly
// Released under the MIT licence, see License.txt

#include "pch.hpp"
#include "level_graph.h"
#include "path_query_log.h"
#include "xrCommon/xr_unordered_map.h"
#include "xrCore/Threading/ScopeLock.hpp"

#include <algorithm>

namespace PathQueryLog
{
std::atomic<bool> g_on{false};

namespace
{
// Obstacles that move make new sets of closed nodes without an end: past this many ids a new set is not kept, and the
// queries with it cannot be asked again.
constexpr size_t MaxClosedIds = 4 << 20;

Lock g_lock;
string64 g_level;
u32 g_vertex_count;
u64 g_count; // of all queries, the overwritten ones included
xr_vector<Query> g_queries; // a ring
xr_unordered_map<u32, xr_vector<u32>> g_closed;
size_t g_closed_ids;
} // namespace

void start(pcstr level_name)
{
    ScopeLock lock(&g_lock);
    xr_strcpy(g_level, level_name);
    g_vertex_count = 0;
    g_count = 0;
    g_queries.clear();
    g_queries.reserve(Capacity);
    g_closed.clear();
    g_closed_ids = 0;
    g_on = true;
}

u32 hash_of(const xr_vector<u32>& ids) { return _max(crc32(ids.data(), u32(ids.size() * sizeof(u32))), 1u); }

void add(const CLevelGraph& graph, Query query, const xr_vector<u32>* path)
{
    const xr_vector<bool>& open = graph.access_mask();
    xr_vector<u32> closed;
    for (auto at = std::find(open.begin(), open.end(), false); at != open.end(); at = std::find(at + 1, open.end(), false))
        closed.push_back(u32(at - open.begin()));
    query.closed = closed.empty() ? 0 : hash_of(closed);
    query.path = path ? hash_of(*path) : 0;

    ScopeLock lock(&g_lock);
    if (!g_on)
        return;
    g_vertex_count = graph.header().vertex_count();
    if (g_queries.size() < Capacity)
        g_queries.push_back(query);
    else
        g_queries[g_count % Capacity] = query;
    ++g_count;
    if (query.closed && g_closed_ids + closed.size() <= MaxClosedIds && !g_closed.contains(query.closed))
    {
        g_closed_ids += closed.size();
        g_closed.emplace(query.closed, std::move(closed));
    }
}

void stop()
{
    ScopeLock lock(&g_lock);
    if (!g_on)
        return;
    g_on = false;
    if (!g_queries.empty())
    {
        std::rotate(g_queries.begin(), g_queries.begin() + size_t(g_count % g_queries.size()), g_queries.end());
        string_path name, path;
        strconcat(name, "path_queries_", g_level, ".bin");
        FS.update_path(path, "$logs$", name);
        if (IWriter* file = FS.w_open(path))
        {
            Header header{Header::Magic, Header::Version, g_vertex_count, u32(g_queries.size()), u32(g_closed.size()), {}};
            xr_sprintf(header.level, "%.*s", int(sizeof(header.level) - 1), g_level);
            file->w(&header, sizeof(header));
            file->w(g_queries.data(), g_queries.size() * sizeof(Query));
            for (const auto& [hash, ids] : g_closed)
            {
                file->w_u32(hash);
                file->w_u32(u32(ids.size()));
                file->w(ids.data(), ids.size() * sizeof(u32));
            }
            FS.w_close(file);
            const auto none = std::ranges::count(g_queries, 0u, &Query::path);
            const auto given_up = std::ranges::count_if(g_queries, [](const Query& query) { return query.visited >= query.visited_limit; });
            Msg("* [path log] %llu queries, the last %zu saved to %s: %zd without a path, %zd of them given up at the limit of visited nodes",
                g_count, g_queries.size(), path, ptrdiff_t(none), ptrdiff_t(given_up));
        }
        else
            Msg("! [path log] cannot write %s", path);
    }
    else
        Msg("* [path log] nobody asked for a path");
    g_queries = {};
    g_closed = {};
}
} // namespace PathQueryLog
