// Copyright (c) 2026 Grizzly
// Released under the MIT licence, see License.txt
//
// The search of one leg of a long way (ground_pieces.h): by the nodes of the leg's clusters alone.
#pragma once

#include "xrAICore/Navigation/PathManagers/path_manager_level_links.h"

template <typename _dist_type, typename _index_type, typename _iteration_type>
struct SConfinedPath : SLinkedPath<_dist_type, _index_type, _iteration_type>
{
    const LevelGraph::CPieces& pieces;
    const xr_vector<bool>& clusters; // whether each of the level's is the leg's

    SConfinedPath(u32 link_mask_, const LevelGraph::CPieces& pieces_, const xr_vector<bool>& clusters_)
        : SLinkedPath<_dist_type, _index_type, _iteration_type>(link_mask_), pieces(pieces_), clusters(clusters_)
    {
    }
};

template <typename _DataStorage, typename _dist_type, typename _index_type, typename _iteration_type>
class CPathManager<CLevelGraph, _DataStorage, SConfinedPath<_dist_type, _index_type, _iteration_type>, _dist_type, _index_type,
    _iteration_type>
    : public CPathManager<CLevelGraph, _DataStorage, SLinkedPath<_dist_type, _index_type, _iteration_type>, _dist_type, _index_type,
          _iteration_type>
{
    using inherited = CPathManager<CLevelGraph, _DataStorage, SLinkedPath<_dist_type, _index_type, _iteration_type>, _dist_type,
        _index_type, _iteration_type>;
    using _Parameters = SConfinedPath<_dist_type, _index_type, _iteration_type>;

    const LevelGraph::CPieces* m_pieces{};
    const xr_vector<bool>* m_clusters{};

public:
    using const_iterator = typename inherited::const_iterator;

    IC void setup(const CLevelGraph* graph, _DataStorage* data_storage, xr_vector<_index_type>* path, const _index_type& start,
        const _index_type& goal, const _Parameters& parameters)
    {
        inherited::setup(graph, data_storage, path, start, goal, parameters);
        m_pieces = &parameters.pieces;
        m_clusters = &parameters.clusters;
    }

    IC bool is_accessible(const _index_type& vertex_id) const
    {
        return inherited::is_accessible(vertex_id) && m_pieces->lies_in(*m_clusters, vertex_id);
    }
};
