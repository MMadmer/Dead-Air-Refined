// Copyright (c) 2026 Grizzly
// Released under the MIT licence, see License.txt
#include "StdAfx.h"

#include "level/space_restriction_shape.h"

#include "object/space_restrictor.h"
#include "base/ai_space.h"
#include "Common/math/Volume.h"
#include "object/GameObject.h"
#include "xrEngine/xr_collide_form.h"

const CRegionNodes& CSpaceRestrictionShape::nodes() const
{
    std::call_once(m_nodes_are_known, [this] {
        const CLevelGraph& graph = ai().level_graph();
        for (const Volume::Part& part : static_cast<const CCF_Shape*>(m_restrictor.GetCForm())->volume().parts())
        {
            Fmatrix cube;
            cube.mul_43(m_restrictor.XFORM(), part.cube());
            Fbox box;
            box.identity();
            box.xform(cube);
            graph.iterate_vertices(box.vMin, box.vMax,
                [&](const CLevelGraph::CLevelVertex& vertex) { m_nodes.take(*this, graph.vertex_id(&vertex)); });
        }
    });
    return m_nodes;
}

bool CSpaceRestrictionShape::inside(const Fsphere& ball) const { return m_restrictor.inside(ball); }

Fsphere CSpaceRestrictionShape::bounds() const
{
    Fsphere result;
    m_restrictor.Center(result.P);
    result.R = m_restrictor.Radius();
    return result;
}
