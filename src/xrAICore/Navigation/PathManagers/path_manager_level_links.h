// Copyright (c) 2026 Grizzly
// Released under the MIT licence, see License.txt
//
// The search over a level that also goes by links of the kinds it names; with none of them it is the plain one.
#pragma once

#include "xrAICore/Navigation/PathManagers/path_manager_level.h"

template <typename _dist_type, typename _index_type, typename _iteration_type>
struct SLinkedPath : SBaseParameters<_dist_type, _index_type, _iteration_type>
{
    u32 link_mask;

    explicit SLinkedPath(u32 link_mask_) : link_mask(link_mask_) {}
};

template <typename _DataStorage, typename _dist_type, typename _index_type, typename _iteration_type>
class CPathManager<CLevelGraph, _DataStorage, SLinkedPath<_dist_type, _index_type, _iteration_type>, _dist_type, _index_type,
    _iteration_type>
    : public CPathManager<CLevelGraph, _DataStorage, SBaseParameters<_dist_type, _index_type, _iteration_type>, _dist_type,
          _index_type, _iteration_type>
{
    using inherited = CPathManager<CLevelGraph, _DataStorage, SBaseParameters<_dist_type, _index_type, _iteration_type>, _dist_type,
        _index_type, _iteration_type>;
    using _Parameters = SLinkedPath<_dist_type, _index_type, _iteration_type>;

    static constexpr u32 Neighbours = 4;

    std::span<const LevelGraph::SLink> m_links; // from the node the search is on, in the iterator after its neighbours
    u32 m_link_mask{};

public:
    using const_iterator = typename inherited::const_iterator;

    IC void setup(const CLevelGraph* graph, _DataStorage* data_storage, xr_vector<_index_type>* path, const _index_type& start,
        const _index_type& goal, const _Parameters& parameters)
    {
        inherited::setup(graph, data_storage, path, start, goal, parameters);
        m_link_mask = parameters.link_mask;
    }

    IC void begin(const _index_type& vertex_id, const_iterator& begin, const_iterator& end)
    {
        inherited::begin(vertex_id, begin, end);
        m_links = m_link_mask ? this->graph->links().from(vertex_id) : std::span<const LevelGraph::SLink>();
        end = Neighbours + u32(m_links.size());
    }

    IC _index_type get_value(const_iterator& i) const
    {
        if (i < Neighbours)
            return inherited::get_value(i);
        const LevelGraph::SLink& link = m_links[i - Neighbours];
        return (m_link_mask & LevelGraph::link_mask(link.kind)) && !this->graph->spare(link.to) ? link.to : _index_type(-1);
    }

    IC _dist_type evaluate(const _index_type& from, const _index_type& to, const const_iterator& i)
    {
        return i < Neighbours ? inherited::evaluate(from, to, i) : _dist_type(m_links[i - Neighbours].cost);
    }
};
