// Copyright (c) 2026 Grizzly
// Released under the MIT licence, see License.txt
#include "pch.hpp"

#include "level_graph.h"

#include "xrCore/Threading/ParallelFor.hpp"
#include "xrCore/Threading/ScopeLock.hpp"
#include "xrNav/Space.h"

#include <algorithm>
#include <tuple>
#include <utility>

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
    m_graph = &graph;
    m_columns = (graph.column_length() + ClusterCells - 1) / ClusterCells;
    m_rows = (graph.row_length() + ClusterCells - 1) / ClusterCells;
    m_pieces.assign(graph.header().vertex_count(), Nowhere);
    m_clusters.clear();
    m_clusters.resize(size_t(m_columns) * m_rows);
    // Most of a level's grid is empty as a rule: only what holds nodes is looked through.
    m_changed.clear();
    for (u32 id = 0; id < graph.header().vertex_count(); ++id)
        change(id);
    std::ranges::sort(m_changed);
    refresh();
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
}

void CPieces::refresh()
{
    if (m_changed.empty())
        return;
    constexpr size_t clusters_at_once = 32;
    xr_parallel_for("ai map: pieces", TaskRange<size_t>(0, m_changed.size(), clusters_at_once), [this](const TaskRange<size_t>& range) {
        for (size_t i = range.begin(); i != range.end(); ++i)
            split(m_changed[i]);
    });

    ++m_version;
    xr_vector<u32> touched;
    const auto touch = [&](u32 cluster) {
        if (std::exchange(m_clusters[cluster].version, m_version) != m_version)
            touched.push_back(cluster);
    };
    for (const u32 cluster : m_changed)
    {
        m_clusters[cluster].changed = false;
        touch(cluster);
        for_neighbours(cluster, touch);
    }
    m_changed.clear();
    xr_parallel_for("ai map: crossings", TaskRange<size_t>(0, touched.size(), clusters_at_once), [&](const TaskRange<size_t>& range) {
        for (size_t i = range.begin(); i != range.end(); ++i)
            join(touched[i]);
    });
    count_islands();
}

template <typename Open>
std::unique_ptr<const SClusterCut> CPieces::cut(u32 cluster, const Open& open) const
{
    auto made = std::make_unique<SClusterCut>();
    made->first.reserve(ClusterCells * ClusterCells);
    const int first_x = int(cluster / m_rows * ClusterCells), first_z = int(cluster % m_rows * ClusterCells);
    u32 count = 0;
    for (int x = first_x; x < first_x + int(ClusterCells); ++x)
        for (int z = first_z; z < first_z + int(ClusterCells); ++z)
        {
            made->first.push_back(u16(count));
            for ([[maybe_unused]] const u32 id : m_graph->cell_vertices(x, z))
                ++count;
        }
    VERIFY(count <= u16(-1));
    made->of_nodes.resize(count);
    made->pieces = split(cluster, [&](u32 id) { return m_pieces[id] != Nowhere && open(id); },
        [&](u32 id) -> u16& { return made->of_nodes[place_in(*made, id)]; });
    return made;
}

u32 CPieces::place_in(const SClusterCut& cut, u32 vertex_id) const
{
    u32 x, z;
    m_graph->unpack_xz(m_graph->vertex(vertex_id), x, z);
    u32 place = cut.first[x % ClusterCells * ClusterCells + z % ClusterCells];
    for (const u32 id : m_graph->cell_vertices(int(x), int(z)))
    {
        if (id == vertex_id)
            break;
        ++place;
    }
    return place;
}

// The pieces change between the searches alone. So the first search after that lets go of what is not so any more, and no
// other one is in the middle of it.
void CPieces::open_cuts(const CBorder& border) const
{
    ScopeLock lock(&border.m_lock);
    if (border.m_clusters.empty())
    {
        border.m_clusters.resize(m_clusters.size());
        border.nodes().for_each([&](u32 id) {
            if (const u32 cluster = cluster_of(id); cluster < m_clusters.size())
                border.m_clusters[cluster].touched = true;
        });
    }
    if (std::exchange(border.m_version, m_version) == m_version)
        return;
    for (u32 i = 0; i < m_clusters.size(); ++i)
    {
        CBorder::SCluster& known = border.m_clusters[i];
        if (std::exchange(known.version, m_clusters[i].version) == m_clusters[i].version)
            continue;
        known.cut.reset();
        known.crossings.reset();
    }
}

const SClusterCut* CPieces::cut_by(const CBorder& border, u32 cluster) const
{
    CBorder::SCluster& known = border.m_clusters[cluster];
    if (!known.touched)
        return nullptr;
    ScopeLock lock(&border.m_lock);
    if (!known.cut)
        known.cut = cut(cluster, [&](u32 id) { return !border.nodes()[id]; });
    return known.cut.get();
}

const xr_vector<SCrossing>& CPieces::crossings_by(const CBorder& border, u32 cluster) const
{
    CBorder::SCluster& known = border.m_clusters[cluster];
    bool near_it = known.touched;
    for_neighbours(cluster, [&](u32 other) { near_it |= border.m_clusters[other].touched; });
    if (!near_it)
        return m_clusters[cluster].crossings;

    ScopeLock lock(&border.m_lock);
    if (!known.crossings)
    {
        auto made = std::make_unique<xr_vector<SCrossing>>();
        join(cluster, [&](u32 id) {
            const SClusterCut* cut = m_pieces[id] == Nowhere ? nullptr : cut_by(border, cluster_of(id));
            return cut ? cut->of_nodes[place_in(*cut, id)] : m_pieces[id];
        }, *made);
        known.crossings = std::move(made);
    }
    return *known.crossings;
}

bool CPieces::apart(u32 from, u32 to) const
{
    VERIFY(m_changed.empty());
    if (m_pieces[from] == Nowhere || m_pieces[to] == Nowhere)
        return false;
    return m_islands[m_first[cluster_of(from)] + m_pieces[from]] != m_islands[m_first[cluster_of(to)] + m_pieces[to]];
}

// One search over the pieces. Clusters with closed nodes are in other pieces for it: as the border leaves them, or in its
// own where nodes are closed besides that. Each is looked at when the search comes there.
class CPieces::CPlan
{
    static constexpr u32 None = u32(-1);

    struct SView
    {
        const SClusterCut* cut{}; // null: it is in the level's pieces
        const xr_vector<SCrossing>* crossings{};
        u32 first{None}; // of its pieces among those the search knows
        bool is_cut_known{};
        bool own{}; // nodes of it are closed to this search alone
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
    const CNodeMask& m_open;
    const CBorder* const m_border;
    const u32 m_from;
    xr_vector<SView> m_views; // by cluster
    xr_vector<std::unique_ptr<const SClusterCut>> m_cuts;
    xr_vector<std::unique_ptr<const xr_vector<SCrossing>>> m_crossings;
    xr_vector<std::pair<u32, const SLink*>> m_links; // by the cluster they lead from
    xr_vector<SReached> m_reached; // by piece
    xr_vector<SFront> m_front;

    const SClusterCut* cut_of(u32 cluster)
    {
        SView& view = m_views[cluster];
        if (std::exchange(view.is_cut_known, true))
            return view.cut;
        if (view.own)
            view.cut = m_cuts.emplace_back(m_all.cut(cluster, [this](u32 id) { return m_open[id] || id == m_from; })).get();
        else if (m_border)
            view.cut = m_all.cut_by(*m_border, cluster);
        return view.cut;
    }

    u16 piece_of(u32 vertex_id)
    {
        const u16 piece = m_all.m_pieces[vertex_id];
        const SClusterCut* cut = piece == Nowhere ? nullptr : cut_of(m_all.cluster_of(vertex_id));
        return cut ? cut->of_nodes[m_all.place_in(*cut, vertex_id)] : piece;
    }

    const xr_vector<SCrossing>& crossings_of(u32 cluster)
    {
        SView& view = m_views[cluster];
        if (view.crossings)
            return *view.crossings;
        bool own = view.own;
        m_all.for_neighbours(cluster, [&](u32 other) { own |= m_views[other].own; });
        if (own)
        {
            auto made = std::make_unique<xr_vector<SCrossing>>();
            m_all.join(cluster, [this](u32 id) { return piece_of(id); }, *made);
            view.crossings = m_crossings.emplace_back(std::move(made)).get();
        }
        else
            view.crossings = m_border ? &m_all.crossings_by(*m_border, cluster) : &m_all.m_clusters[cluster].crossings;
        return *view.crossings;
    }

    // The number of a piece among those the search knows.
    u32 number_of(u32 cluster, u16 piece)
    {
        SView& view = m_views[cluster];
        if (view.first == None)
        {
            const SClusterCut* cut = cut_of(cluster);
            view.first = u32(m_reached.size());
            m_reached.resize(m_reached.size() + (cut ? cut->pieces : m_all.m_clusters[cluster].pieces));
        }
        return view.first + piece;
    }

    // As the crow flies: whoever goes over the nodes goes straight where the ground lets it.
    float distance(u32 from, u32 to) const
    {
        int from_x, from_z, to_x, to_z;
        m_graph.unpack_xz(m_graph.vertex(from), from_x, from_z);
        m_graph.unpack_xz(m_graph.vertex(to), to_x, to_z);
        return _sqrt(float(_sqr(from_x - to_x) + _sqr(from_z - to_z))) * m_graph.header().cell_size();
    }

    void reach(float cost, u32 entry, u32 before, u32 left, u32 goal)
    {
        const u16 in_cluster = piece_of(entry);
        if (in_cluster == Nowhere)
            return;
        const u32 cluster = m_all.cluster_of(entry), piece = number_of(cluster, in_cluster);
        if (cost >= m_reached[piece].cost)
            return;
        m_reached[piece] = {cost, cluster, entry, before, left};
        m_front.push_back({cost + distance(entry, goal), cost, piece});
        std::push_heap(m_front.begin(), m_front.end());
    }

    void divide(u32 from, u32 to, u32 goal, SLongWay& way) const;

public:
    CPlan(const CPieces& all, const CNodeMask& open, u32 from);
    bool find(u32 to, u32 links, SLongWay& way);
};

CPieces::CPlan::CPlan(const CPieces& all, const CNodeMask& open, u32 from)
    : m_all(all), m_graph(*all.m_graph), m_open(open), m_border(open.border()), m_from(from), m_views(all.m_clusters.size())
{
    if (m_border)
        m_all.open_cuts(*m_border);
    const auto see_alone = [this](u32 id) {
        if (m_all.m_pieces[id] != Nowhere)
            m_views[m_all.cluster_of(id)].own = true;
    };
    open.for_closed_alone(see_alone);
    if (!open[from])
        see_alone(from);
}

bool CPieces::CPlan::find(u32 to, u32 links, SLongWay& way)
{
    const u16 in_cluster = piece_of(to);
    if (in_cluster == Nowhere)
        return false;
    if (links)
    {
        for (const SLink& link : m_graph.links().all())
            if ((links & link_mask(link.kind)) && m_all.m_pieces[link.from] != Nowhere)
                m_links.emplace_back(m_all.cluster_of(link.from), &link);
        std::ranges::stable_sort(m_links, {}, &std::pair<u32, const SLink*>::first);
    }

    const float step = m_graph.header().cell_size();
    const u32 goal = number_of(m_all.cluster_of(to), in_cluster);
    reach(0.f, m_from, None, None, to);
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
            divide(m_from, to, goal, way);
            return true;
        }
        const u16 piece = u16(front.piece - m_views[at.cluster].first);
        for (const SCrossing& crossing : std::ranges::equal_range(crossings_of(at.cluster), piece, {}, &SCrossing::piece))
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
        if (nodes && nodes + more > Nav::g_ground_ways->slice)
        {
            way.legs.push_back({from, at.left, first, u32(way.clusters.size()), nodes});
            from = at.entry;
            first = u32(way.clusters.size());
            nodes = 0;
        }
        nodes += more;
        way.clusters.push_back(at.cluster);
    }
    way.legs.push_back({from, to, first, u32(way.clusters.size()), nodes});
}

bool CPieces::find(const CNodeMask& open, u32 from, u32 to, u32 links, SLongWay& way) const
{
    if (m_pieces[from] == Nowhere || m_pieces[to] == Nowhere)
        return false;
    return CPlan(*this, open, from).find(to, links, way);
}
} // namespace LevelGraph
