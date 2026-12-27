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

namespace
{
xr_vector<u32> closed_of(const CLevelGraph& graph)
{
    xr_vector<u32> closed;
    graph.access_mask().for_closed([&](u32 id) { closed.push_back(id); });
    return closed;
}
} // namespace

void Record::begin(const Nav::Query& query, const u32 visits)
{
    m_on = is_on();
    m_query = {.start = query.from, .goal = query.to, .visited_limit = u16(_min(visits, u32(u16(-1)))), .links = u16(query.links)};
}

u64 Record::begin_slice(const CLevelGraph& graph, const u32 from)
{
    const xr_vector<u32> closed = closed_of(graph);
    const u32 hash = closed.empty() ? 0 : hash_of(closed);
    if (!m_query.slices)
        m_query.closed = hash;
    m_query.moved |= from != m_query.start || hash != m_query.closed;
    m_query.slices = u8(_min(m_query.slices + 1, 255));
    return CPU::QPC();
}

void Record::end_slice(const u64 begun) { m_query.microseconds += u32((CPU::QPC() - begun) / (CPU::qpc_freq / 1000000)); }

void Record::end(const CLevelGraph& graph, const Answer answer, const xr_vector<u32>* path)
{
    if (!m_on)
        return;
    m_query.answer = answer;
    m_query.path = path ? hash_of(*path) : 0;
    xr_vector<u32> closed;
    if (m_query.closed && !m_query.moved)
        closed = closed_of(graph);

    ScopeLock lock(&g_lock);
    if (!g_on)
        return;
    g_vertex_count = graph.header().vertex_count();
    if (g_queries.size() < Capacity)
        g_queries.push_back(m_query);
    else
        g_queries[g_count % Capacity] = m_query;
    ++g_count;
    if (!closed.empty() && g_closed_ids + closed.size() <= MaxClosedIds && !g_closed.contains(m_query.closed))
    {
        g_closed_ids += closed.size();
        g_closed.emplace(m_query.closed, std::move(closed));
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
            const auto with = [](const Answer answer) { return u32(std::ranges::count(g_queries, answer, &Query::answer)); };
            const auto slowest = std::ranges::max(g_queries, {}, [](const Query& query) { return query.microseconds / _max(query.slices, u8(1)); });
            Msg("* [path log] %llu queries, the last %zu saved to %s: %u found, %u goals on other ground, %u out of reach, %u closed off, "
                "%u given up; the slowest took %u us in %u slice(s)",
                g_count, g_queries.size(), path, with(Answer::Found), with(Answer::Apart), with(Answer::NoWay), with(Answer::NoPlan),
                with(Answer::GivenUp), slowest.microseconds, u32(slowest.slices));

            u64 spent = 0, seen = 0;
            u32 sliced = 0;
            xr_vector<u32> goals;
            goals.reserve(g_queries.size());
            for (const Query& query : g_queries)
            {
                spent += query.microseconds;
                seen += query.visited;
                sliced += query.slices > 1 ? 1 : 0;
                goals.push_back(query.goal);
            }
            std::ranges::sort(goals);
            const size_t repeated = std::ranges::unique(goals).size();
            Msg("* [path log] the saved ones took %.1f ms of all threads, saw %llu nodes and went to %zu goals; %u took more than one slice",
                double(spent) / 1000.0, seen, goals.size() - repeated, sliced);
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
