////////////////////////////////////////////////////////////////////////////
//	Module 		: CEdge.h
//	Created 	: 14.01.2004
//  Modified 	: 19.02.2005
//	Author		: Dmitriy Iassenev
//	Description : Graph edge class template
////////////////////////////////////////////////////////////////////////////

#pragma once

#include <variant>

// What a graph has nothing to say of: it takes no place in an edge.
using CGraphNoData = std::monostate;

template <typename _edge_data_type>
class CGraphEdgeData
{
    _edge_data_type m_data{};

public:
    const _edge_data_type& data() const { return m_data; }
    _edge_data_type& data() { return m_data; }
};

template <>
class CGraphEdgeData<CGraphNoData>
{
};

template <typename _edge_weight_type, typename _vertex_type, typename _edge_data_type>
class CGraphEdge : public CGraphEdgeData<_edge_data_type>
{
public:
    using edge_weight_type = _edge_weight_type;
    using vertex_type = _vertex_type;
    using vertex_id_type = typename _vertex_type::vertex_id_type;

private:
    _edge_weight_type m_weight;
    _vertex_type* m_vertex;

public:
    CGraphEdge(const _edge_weight_type& weight, _vertex_type* vertex) : m_weight(weight), m_vertex(vertex)
    {
        VERIFY(vertex);
    }

    const _edge_weight_type& weight() const { return m_weight; }
    _vertex_type* vertex() const { return m_vertex; }
    const vertex_id_type& vertex_id() const { return m_vertex->vertex_id(); }

    bool operator==(const vertex_id_type& id) const { return vertex_id() == id; }
    bool operator==(const CGraphEdge& other) const
    {
        return m_weight == other.m_weight && vertex_id() == other.vertex_id();
    }
};
