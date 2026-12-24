// Copyright (c) 2026 Grizzly
// Released under the MIT licence, see License.txt
#include "StdAfx.h"

#include "space_restriction_shape.h"

#include "space_restrictor.h"

void CSpaceRestrictionShape::fill_shape(const CCF_Shape::shape_def& shape) const
{
    Fvector start, dest;
    switch (shape.type)
    {
    case 0:
    {
        Fvector centre;
        m_restrictor.XFORM().transform_tiny(centre, shape.data.sphere.P);
        const Fvector extent = Fvector().set(shape.data.sphere.R, 0.f, shape.data.sphere.R);
        start.sub(centre, extent);
        dest.add(centre, extent);
        break;
    }
    case 1:
    {
        Fmatrix cube;
        cube.mul_43(m_restrictor.XFORM(), shape.data.box);
        Fbox box;
        box.identity();
        box.xform(cube);
        start = box.vMin;
        dest = box.vMax;
        break;
    }
    default: NODEFAULT;
    }

    const CLevelGraph& graph = ai().level_graph();
    graph.iterate_vertices(start, dest, [&](const CLevelGraph::CLevelVertex& vertex) {
        const u32 node = graph.vertex_id(&vertex);
        if (is_node_inside(*this, node, true) && !is_node_inside(*this, node, false))
            m_border.push_back(node);
    });
}

const xr_vector<u32>& CSpaceRestrictionShape::border() const
{
    std::call_once(m_border_is_known, [this] {
        for (const CCF_Shape::shape_def& shape : static_cast<CCF_Shape*>(m_restrictor.GetCForm())->Shapes())
            fill_shape(shape);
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
