// Copyright (c) 2026 Grizzly
// Released under the MIT licence, see License.txt
#include "StdAfx.h"

#include "space_restriction_shape.h"

#include "space_restrictor.h"

void CSpaceRestrictionShape::fill_shape(const Volume::Part& part) const
{
    Fmatrix cube;
    cube.mul_43(m_restrictor.XFORM(), part.cube());
    Fbox box;
    box.identity();
    box.xform(cube);

    const CLevelGraph& graph = ai().level_graph();
    graph.iterate_vertices(box.vMin, box.vMax, [&](const CLevelGraph::CLevelVertex& vertex) {
        const u32 node = graph.vertex_id(&vertex);
        if (is_node_inside(*this, node, true) && !is_node_inside(*this, node, false))
            m_border.push_back(node);
    });
}

const xr_vector<u32>& CSpaceRestrictionShape::border() const
{
    std::call_once(m_border_is_known, [this] {
        for (const Volume::Part& part : static_cast<const CCF_Shape*>(m_restrictor.GetCForm())->volume().parts())
            fill_shape(part);
        sort_border(m_border);
    });
    return m_border;
}

bool CSpaceRestrictionShape::inside(const Fsphere& ball) const { return m_restrictor.inside(ball); }

Fsphere CSpaceRestrictionShape::bounds() const
{
    Fsphere result;
    m_restrictor.Center(result.P);
    result.R = m_restrictor.Radius();
    return result;
}
