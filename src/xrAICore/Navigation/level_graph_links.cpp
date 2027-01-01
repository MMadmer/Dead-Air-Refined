// Copyright (c) 2026 Grizzly
// Released under the MIT licence, see License.txt

#include "pch.hpp"
#include "level_graph.h"

namespace LevelGraph
{
void CLinks::build(xr_vector<SLink> links, u32 vertex_count)
{
    m_links = std::move(links);
    std::ranges::stable_sort(m_links, {}, &SLink::from);
    m_marks.clear();
    if (m_links.empty())
        return;
    m_marks.resize(vertex_count / NodesInBit / 64 + 1);
    for (const SLink& link : m_links)
        m_marks[link.from / NodesInBit / 64] |= u64(1) << (link.from / NodesInBit % 64);
}

const SLink* CLinks::between(u32 from_vertex_id, u32 to_vertex_id, u32 mask) const
{
    const SLink* result = nullptr;
    for (const SLink& link : from(from_vertex_id))
    {
        if (link.to == to_vertex_id && (mask & link_mask(link.kind)) && (!result || link.cost < result->cost))
            result = &link;
    }
    return result;
}

u32 link_mask(const CInifile& config, pcstr section, pcstr line)
{
    if (!config.line_exist(section, line))
        return 0;
    u32 mask = 0;
    pcstr words = config.r_string(section, line);
    string64 word;
    for (int i = 0, count = _GetItemCount(words); i < count; ++i)
    {
        ELink kind;
        if (XMS::LevelLinkKind(_GetItem(words, i, word), kind))
            mask |= link_mask(kind);
        else if (*word)
            Msg("! [%s] %s: a link of a level is of no kind \"%s\"", section, line, word);
    }
    return mask;
}
} // namespace LevelGraph

u32 CLevelGraph::stretch_end(const std::span<const u32> way, u32 begin, const u32 links) const
{
    if (!links)
        return u32(way.size()) - 1;
    const auto neighbours = [this](u32 from, u32 to) {
        const auto* node = vertex(from);
        return node->link(0) == to || node->link(1) == to || node->link(2) == to || node->link(3) == to;
    };
    while (begin + 1 < way.size() && neighbours(way[begin], way[begin + 1]))
        ++begin;
    return begin;
}

void CLevelGraph::set_links(xr_vector<LevelGraph::SLink> links)
{
    std::erase_if(links, [this](const LevelGraph::SLink& link) { return !valid_vertex_id(link.from) || !valid_vertex_id(link.to); });
    m_links.build(std::move(links), header().vertex_count());
}

// The links the modules lay over the level. A link begins and ends on the floor under its places; one to take off by may
// have an end in the air and is nothing to who walks then.
void CLevelGraph::xms_read_links(pcstr level_name)
{
    XMS::LevelThings things;
    XMS::ReadLevelThings(level_name, things);
    if (things.links.empty())
        return;
    const auto floor_under = [this](const Fvector& position) {
        const u32 id = valid_vertex_position(position) ? vertex_id(position) : u32(-1);
        const bool on_floor = valid_vertex_id(id) &&
            _abs(vertex_plane_y(id, position.x, position.z) - position.y) < LevelGraph::g_node_rules->link_height;
        return on_floor ? id : u32(-1);
    };
    xr_vector<LevelGraph::SLink> links;
    for (const XMS::LevelLink& link : things.links)
    {
        const u32 from = floor_under(link.position), to = floor_under(link.to);
        if (!valid_vertex_id(from) || !valid_vertex_id(to) || from == to)
        {
            if (link.kind == XMS::ELevelLink::Takeoff)
                continue;
            Msg("! [level links] %s: [link:%s] %s, left out", level_name, link.name.c_str(),
                from == to && valid_vertex_id(from) ? "begins and ends in one place" :
                    valid_vertex_id(from)           ? "ends where nobody can stand" :
                                                      "begins where nobody can stand");
            continue;
        }
        const float cost = link.cost > 0.f ? link.cost : _max(link.position.distance_to(link.to), header().cell_size());
        links.push_back({from, to, cost, link.kind});
        if (link.both)
            links.push_back({to, from, cost, link.kind});
    }
    Msg("* [level links] %s: %u", level_name, u32(links.size()));
    set_links(std::move(links));
}
