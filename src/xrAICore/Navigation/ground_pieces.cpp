// Copyright (c) 2026 Grizzly
// Released under the MIT licence, see License.txt
#include "pch.hpp"

#include "level_graph.h"

#include "xrCore/Threading/ParallelFor.hpp"
#include "xrCore/Threading/ScopeLock.hpp"
#include "xrNav/Space.h"

#include <algorithm>
#include <tuple>

namespace LevelGraph
{
u32 CPieces::cluster_of(u32 vertex_id) const
{
    u32 x, z;
    m_graph->unpack_xz(m_graph->vertex(vertex_id), x, z);
    return x / ClusterCells * m_rows + z / ClusterCells;
}

// In the order of the cells: along a border the nodes follow each other.
template <typename F>
void CPieces::for_nodes(u32 cluster, const F& found) const
{
    const int first_x = int(cluster / m_rows * ClusterCells), first_z = int(cluster % m_rows * ClusterCells);
    for (int x = first_x; x < first_x + int(ClusterCells); ++x)
        for (int z = first_z; z < first_z + int(ClusterCells); ++z)
            for (const u32 id : m_graph->cell_vertices(x, z))
                found(id);
}

template <typename F>
void CPieces::for_neighbours(u32 cluster, const F& found) const
{
    const u32 column = cluster / m_rows, row = cluster % m_rows;
    if (column)
        found(cluster - m_rows);
    if (column + 1 < m_columns)
        found(cluster + m_rows);
    if (row)
        found(cluster - 1);
    if (row + 1 < m_rows)
        found(cluster + 1);
}

// Says the piece of every node of the cluster and returns how many there are. Two nodes are of one piece when each has a
// link to the other.
template <typename Open, typename Piece>
u32 CPieces::split(u32 cluster, const Open& open, const Piece& piece_of) const
{
    const CLevelGraph& graph = *m_graph;
    const auto leads = [&](u32 from, u32 to) {
        const auto* node = graph.vertex(from);
        return node->link(0) == to || node->link(1) == to || node->link(2) == to || node->link(3) == to;
    };
    for_nodes(cluster, [&](u32 id) { piece_of(id) = Nowhere; });
    u16 count = 0;
    xr_vector<u32> front;
    for_nodes(cluster, [&](u32 id) {
        if (piece_of(id) != Nowhere || !open(id))
            return;
        piece_of(id) = count;
        front.push_back(id);
        while (!front.empty())
        {
            const u32 from = front.back();
            front.pop_back();
            for (u8 side = 0; side < 4; ++side)
            {
                const u32 to = graph.vertex(from)->link(side);
                if (!graph.valid_vertex_id(to) || cluster_of(to) != cluster || !open(to) || piece_of(to) != Nowhere || !leads(to, from))
                    continue;
                piece_of(to) = count;
                front.push_back(to);
            }
        }
        ++count;
    });
    return count;
}

template <typename Piece>
void CPieces::join(u32 cluster, const Piece& piece_of, xr_vector<SCrossing>& crossings) const
{
    struct SStep
    {
        u32 to_cluster;
        u16 piece, to_piece;
        u32 from, to;

        auto way() const { return std::tuple(piece, to_cluster, to_piece); }
    };
    xr_vector<SStep> steps;
    for_nodes(cluster, [&](u32 from) {
        const u16 piece = piece_of(from);
        if (piece == Nowhere)
            return;
        for (u8 side = 0; side < 4; ++side)
        {
            const u32 to = m_graph->vertex(from)->link(side);
            const u16 to_piece = m_graph->valid_vertex_id(to) ? piece_of(to) : Nowhere;
            if (to_piece == Nowhere)
                continue;
            if (const u32 to_cluster = cluster_of(to); to_cluster != cluster || to_piece != piece)
                steps.push_back({to_cluster, piece, to_piece, from, to});
        }
    });
    std::ranges::stable_sort(steps, {}, &SStep::way);
    crossings.clear();
    for (auto first = steps.cbegin(); first != steps.cend();)
    {
        const auto end = std::find_if(first, steps.cend(), [&](const SStep& step) { return step.way() != first->way(); });
        const SStep& middle = first[(end - first) / 2];
        crossings.push_back({middle.from, middle.to, middle.piece});
        first = end;
    }
}

void CPieces::split(u32 index)
{
    SCluster& cluster = m_clusters[index];
    cluster.nodes = 0;
    for_nodes(index, [&](u32) { ++cluster.nodes; });
    cluster.pieces = split(index, [&](u32 id) { return !m_graph->spare(id); }, [&](u32 id) -> u16& { return m_pieces[id]; });
}

void CPieces::join(u32 index)
{
    join(index, [&](u32 id) { return m_pieces[id]; }, m_clusters[index].crossings);
}

void CPieces::count_islands()
{
    m_first.assign(1, 0);
    for (const SCluster& cluster : m_clusters)
        m_first.push_back(m_first.back() + cluster.pieces);

    m_islands.resize(m_first.back());
    for (u32 i = 0; i < m_islands.size(); ++i)
        m_islands[i] = i;
    const auto island_of = [this](u32 piece) {
        while (m_islands[piece] != piece)
            piece = m_islands[piece] = m_islands[m_islands[piece]];
        return piece;
    };
    for (u32 i = 0; i < m_clusters.size(); ++i)
        for (const SCrossing& crossing : m_clusters[i].crossings)
        {
            const u32 one = island_of(m_first[i] + crossing.piece);
            const u32 other = island_of(m_first[cluster_of(crossing.to)] + m_pieces[crossing.to]);
            m_islands[_max(one, other)] = _min(one, other);
        }
    for (u32 i = 0; i < m_islands.size(); ++i)
        m_islands[i] = island_of(i);
}

void CPieces::build(const CLevelGraph& graph)
{
    constexpr size_t clusters_at_once = 32;
    m_graph = &graph;
    m_columns = (graph.column_length() + ClusterCells - 1) / ClusterCells;
    m_rows = (graph.row_length() + ClusterCells - 1) / ClusterCells;
    m_pieces.assign(graph.header().vertex_count(), Nowhere);
    m_clusters.clear();
    m_clusters.resize(size_t(m_columns) * m_rows);
    m_changed.clear();
    m_stale = false;
    const TaskRange<u32> all(0, cluster_count(), clusters_at_once);
    xr_parallel_for("ai map: pieces", all, [this](const TaskRange<u32>& range) {
        for (u32 i = range.begin(); i != range.end(); ++i)
            split(i);
    });
    xr_parallel_for("ai map: crossings", all, [this](const TaskRange<u32>& range) {
        for (u32 i = range.begin(); i != range.end(); ++i)
            join(i);
    });
    count_islands();
}

void CPieces::change(u32 vertex_id)
{
    if (m_clusters.empty())
        return;
    const u32 index = cluster_of(vertex_id);
    if (index >= m_clusters.size() || m_clusters[index].changed)
        return;
    m_clusters[index].changed = true;
    m_changed.push_back(index);
    m_stale = true;
}

void CPieces::refresh()
{
    if (!m_stale.load(std::memory_order_acquire))
        return;
    ScopeLock lock(&m_lock);
    if (!m_stale.load(std::memory_order_relaxed))
        return;
    xr_vector<u32> touched = m_changed;
    for (const u32 cluster : m_changed)
    {
        split(cluster);
        m_clusters[cluster].changed = false;
        for_neighbours(cluster, [&](u32 other) { touched.push_back(other); });
    }
    m_changed.clear();
    std::ranges::sort(touched);
    const auto same = std::ranges::unique(touched);
    touched.erase(same.begin(), same.end());
    for (const u32 cluster : touched)
        join(cluster);
    count_islands();
    m_stale.store(false, std::memory_order_release);
}

bool CPieces::apart(u32 from, u32 to) const
{
    if (m_pieces[from] == Nowhere || m_pieces[to] == Nowhere)
        return false;
    return m_islands[m_first[cluster_of(from)] + m_pieces[from]] != m_islands[m_first[cluster_of(to)] + m_pieces[to]];
}

// One search over the pieces. The clusters with closed nodes are in other pieces for it.
class CPieces::CPlan
{
    static constexpr u32 None = u32(-1);

    // A cluster this search sees otherwise than the others do.
    struct SOwn
    {
        u32 cluster;
        u32 pieces{};
        xr_vector<u32> first; // of every cell: the nodes in the cells before it
        xr_vector<u16> of_nodes; // in the order of the cells
        xr_vector<SCrossing> crossings;
    };
    struct SReached
    {
        float cost{type_max<float>};
        u32 cluster, entry; // the node the way comes in by
        u32 before, left; // the piece it comes from, and the node it leaves that by
    };
    struct SFront
    {
        float total, cost;
        u32 piece;

        bool operator<(const SFront& other) const { return total > other.total; } // the least on the top of a heap
    };

    const CPieces& m_all;
    const CLevelGraph& m_graph;
    xr_vector<SOwn> m_own; // those in other pieces, then their neighbours, whose crossings alone are other ones
    u32 m_split{}; // how many of them are in other pieces
    xr_vector<u32> m_own_of; // by cluster
    xr_vector<u32> m_first; // as in CPieces
    xr_vector<std::pair<u32, const SLink*>> m_links; // by the cluster they lead from
    xr_vector<SReached> m_reached; // by piece
    xr_vector<SFront> m_front;

    void take(u32 cluster)
    {
        if (m_own_of[cluster] != None)
            return;
        m_own_of[cluster] = u32(m_own.size());
        m_own.push_back({cluster});
    }

    u16& own_piece_of(SOwn& own, u32 vertex_id) const
    {
        u32 x, z;
        m_graph.unpack_xz(m_graph.vertex(vertex_id), x, z);
        u32 place = own.first[x % ClusterCells * ClusterCells + z % ClusterCells];
        for (const u32 id : m_graph.cell_vertices(int(x), int(z)))
        {
            if (id == vertex_id)
                break;
            ++place;
        }
        return own.of_nodes[place];
    }

    u16 piece_of(u32 vertex_id)
    {
        const u16 piece = m_all.m_pieces[vertex_id];
        if (piece == Nowhere)
            return Nowhere;
        const u32 own = m_own_of[m_all.cluster_of(vertex_id)];
        return own < m_split ? own_piece_of(m_own[own], vertex_id) : piece;
    }

    void count_nodes(SOwn& own) const
    {
        const int first_x = int(own.cluster / m_all.m_rows * ClusterCells), first_z = int(own.cluster % m_all.m_rows * ClusterCells);
        own.first.reserve(ClusterCells * ClusterCells);
        u32 count = 0;
        for (int x = first_x; x < first_x + int(ClusterCells); ++x)
            for (int z = first_z; z < first_z + int(ClusterCells); ++z)
            {
                own.first.push_back(count);
                for ([[maybe_unused]] const u32 id : m_graph.cell_vertices(x, z))
                    ++count;
            }
        own.of_nodes.resize(count);
    }

    const xr_vector<SCrossing>& crossings(u32 cluster) const
    {
        return m_own_of[cluster] == None ? m_all.m_clusters[cluster].crossings : m_own[m_own_of[cluster]].crossings;
    }

    // As the way of a walker is measured: along the axes of the grid.
    float distance(u32 from, u32 to) const
    {
        int from_x, from_z, to_x, to_z;
        m_graph.unpack_xz(m_graph.vertex(from), from_x, from_z);
        m_graph.unpack_xz(m_graph.vertex(to), to_x, to_z);
        return float(_abs(from_x - to_x) + _abs(from_z - to_z)) * m_graph.header().cell_size();
    }

    void reach(float cost, u32 entry, u32 before, u32 left, u32 goal)
    {
        const u16 in_cluster = piece_of(entry);
        if (in_cluster == Nowhere)
            return;
        const u32 cluster = m_all.cluster_of(entry), piece = m_first[cluster] + in_cluster;
        if (cost >= m_reached[piece].cost)
            return;
        m_reached[piece] = {cost, cluster, entry, before, left};
        m_front.push_back({cost + distance(entry, goal), cost, piece});
        std::push_heap(m_front.begin(), m_front.end());
    }

    void divide(u32 from, u32 to, u32 goal, SLongWay& way) const;

public:
    CPlan(const CPieces& all, const CNodeMask& open, u32 from);
    bool find(u32 from, u32 to, u32 links, SLongWay& way);
};

CPieces::CPlan::CPlan(const CPieces& all, const CNodeMask& open, u32 from) : m_all(all), m_graph(*all.m_graph), m_own_of(all.m_clusters.size(), None)
{
    open.for_closed([&](u32 id) {
        if (id != from && m_all.m_pieces[id] != Nowhere)
            take(m_all.cluster_of(id));
    });
    const u32 split = u32(m_own.size());
    for (SOwn& own : m_own)
    {
        count_nodes(own);
        own.pieces = m_all.split(own.cluster, [&](u32 id) { return (open[id] || id == from) && m_all.m_pieces[id] != Nowhere; },
            [&](u32 id) -> u16& { return own_piece_of(own, id); });
    }
    m_split = split;
    for (u32 i = 0; i < split; ++i)
        m_all.for_neighbours(m_own[i].cluster, [&](u32 cluster) { take(cluster); });
    for (SOwn& own : m_own)
        m_all.join(own.cluster, [&](u32 id) { return piece_of(id); }, own.crossings);

    m_first.reserve(m_own_of.size() + 1);
    m_first.push_back(0);
    for (u32 i = 0; i < m_own_of.size(); ++i)
        m_first.push_back(m_first.back() + (m_own_of[i] < m_split ? m_own[m_own_of[i]].pieces : m_all.m_clusters[i].pieces));
}

bool CPieces::CPlan::find(u32 from, u32 to, u32 links, SLongWay& way)
{
    if (piece_of(to) == Nowhere)
        return false;
    if (links)
    {
        for (const SLink& link : m_graph.links().all())
            if ((links & link_mask(link.kind)) && piece_of(link.from) != Nowhere)
                m_links.emplace_back(m_all.cluster_of(link.from), &link);
        std::ranges::stable_sort(m_links, {}, &std::pair<u32, const SLink*>::first);
    }

    const float step = m_graph.header().cell_size();
    const u32 goal = m_first[m_all.cluster_of(to)] + piece_of(to);
    m_reached.assign(m_first.back(), SReached{});
    reach(0.f, from, None, None, to);
    while (!m_front.empty())
    {
        const SFront front = m_front.front();
        std::pop_heap(m_front.begin(), m_front.end());
        m_front.pop_back();
        const SReached at = m_reached[front.piece];
        if (front.cost > at.cost)
            continue;
        if (front.piece == goal)
        {
            divide(from, to, goal, way);
            return true;
        }
        const u16 piece = u16(front.piece - m_first[at.cluster]);
        for (const SCrossing& crossing : std::ranges::equal_range(crossings(at.cluster), piece, {}, &SCrossing::piece))
            reach(at.cost + distance(at.entry, crossing.from) + step, crossing.to, front.piece, crossing.from, to);
        for (const auto& [cluster, link] : std::ranges::equal_range(m_links, at.cluster, {}, &std::pair<u32, const SLink*>::first))
            if (piece_of(link->from) == piece)
                reach(at.cost + distance(at.entry, link->from) + link->cost, link->to, front.piece, link->from, to);
    }
    return false;
}

void CPieces::CPlan::divide(u32 from, u32 to, u32 goal, SLongWay& way) const
{
    xr_vector<u32> pieces;
    for (u32 piece = goal; piece != None; piece = m_reached[piece].before)
        pieces.push_back(piece);

    way.legs.clear();
    way.clusters.clear();
    u32 first = 0, nodes = 0;
    for (auto piece = pieces.crbegin(); piece != pieces.crend(); ++piece)
    {
        const SReached& at = m_reached[*piece];
        if (std::find(way.clusters.begin() + first, way.clusters.end(), at.cluster) != way.clusters.end())
            continue;
        const u32 more = m_all.m_clusters[at.cluster].nodes;
        if (nodes && nodes + more >= Nav::Query::AllowedVisits)
        {
            way.legs.push_back({from, at.left, first, u32(way.clusters.size())});
            from = at.entry;
            first = u32(way.clusters.size());
            nodes = 0;
        }
        nodes += more;
        way.clusters.push_back(at.cluster);
    }
    way.legs.push_back({from, to, first, u32(way.clusters.size())});
}

bool CPieces::find(const CNodeMask& open, u32 from, u32 to, u32 links, SLongWay& way) const
{
    if (m_pieces[from] == Nowhere || m_pieces[to] == Nowhere)
        return false;
    return CPlan(*this, open, from).find(from, to, links, way);
}
} // namespace LevelGraph
