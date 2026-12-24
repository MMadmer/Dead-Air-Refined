////////////////////////////////////////////////////////////////////////////
//	Module 		: space_restriction_shape.cpp
//	Created 	: 17.08.2004
//  Modified 	: 27.08.2004
//	Author		: Dmitriy Iassenev
//	Description : Space restriction shape
////////////////////////////////////////////////////////////////////////////

#include "StdAfx.h"

#include <mutex>

#include "space_restriction_shape.h"
#include "ai_space.h"
#include "xrAICore/Navigation/level_graph.h"
#include "space_restrictor.h"
#include "xrAICore/Navigation/graph_engine.h"

struct CBorderMergePredicate
{
    CSpaceRestrictionShape* m_restriction;

    IC CBorderMergePredicate(CSpaceRestrictionShape* restriction) { m_restriction = restriction; }
    IC void operator()(const CLevelGraph::CLevelVertex& vertex) const
    {
        if (m_restriction->inside(ai().level_graph().vertex_id(&vertex), true) &&
            !m_restriction->inside(ai().level_graph().vertex_id(&vertex), false))
            m_restriction->m_border.push_back(ai().level_graph().vertex_id(&vertex));
    }

    IC bool operator()(u32 level_vertex_id) const { return (m_restriction->inside(level_vertex_id, false)); }
};

#ifdef DEBUG
struct CShapeTestPredicate
{
    CSpaceRestrictionShape* m_restriction;

    IC CShapeTestPredicate(CSpaceRestrictionShape* restriction) { m_restriction = restriction; }
    IC void operator()(const CLevelGraph::CLevelVertex& vertex) const
    {
        if (m_restriction->inside(ai().level_graph().vertex_id(&vertex), false))
            m_restriction->m_test_storage.push_back(ai().level_graph().vertex_id(&vertex));
    }
};
#endif

void CSpaceRestrictionShape::fill_shape(const Volume::Part& part)
{
    Fmatrix cube;
    cube.mul_43(m_restrictor->XFORM(), part.cube());
    Fbox box;
    box.identity();
    box.xform(cube);
    ai().level_graph().iterate_vertices(box.vMin, box.vMax, CBorderMergePredicate(this));

#ifdef DEBUG
    ai().level_graph().iterate_vertices(box.vMin, box.vMax, CShapeTestPredicate(this));
#endif
}

void CSpaceRestrictionShape::initialize()
{
    if (m_initialized)
        return;

    // Deferred builds run on whichever thread asks first: path builds execute as tasks and the
    // main thread joins them through TaskScheduler::Wait, so two builders can reach the same
    // border at once. One process-wide lock is enough - it is taken only until a shape is built,
    // once per shape, and a ready border is read lock-free through the atomic flag.
    static std::mutex s_border_build_lock;
    std::lock_guard lock(s_border_build_lock);

    if (m_initialized)
        return;

    build_border();
    m_initialized = true;
}

void CSpaceRestrictionShape::build_border()
{
    m_border.clear();
    for (const Volume::Part& part : static_cast<const CCF_Shape*>(m_restrictor->GetCForm())->volume().parts())
        fill_shape(part);

    {
        m_border.erase(std::remove_if(m_border.begin(), m_border.end(), CBorderMergePredicate(this)), m_border.end());
    }

    process_borders();
}

#ifdef DEBUG
void CSpaceRestrictionShape::test_correctness()
{
    m_correct = true;

    if (m_test_storage.empty())
        return;

    // leave only unique nodes in m_test_storage
    std::sort(m_test_storage.begin(), m_test_storage.end());
    m_test_storage.erase(std::unique(m_test_storage.begin(), m_test_storage.end()), m_test_storage.end());

    // flood
    ai().level_graph().set_mask(border());

    xr_vector<u32> nodes;
    ai().graph_engine().search(
        ai().level_graph(), m_test_storage.back(), m_test_storage.back(), &nodes, GraphEngineSpace::CFlooder());

    ai().level_graph().clear_mask(border());

    // compare
    m_correct = (m_test_storage.size() == nodes.size());

    //////////////////////////////////////////////////////////////////////////
    // SHOW NODES THAT NOT FLOODED
    //////////////////////////////////////////////////////////////////////////

}
#endif

bool CSpaceRestrictionShape::inside(const Fsphere& sphere)
{
    // Pure shape-geometry test: legal before the border is built (the border build itself and
    // compositions call it on not-yet-initialized shapes).
    VERIFY(m_restrictor);
    return (m_restrictor->inside(sphere));
}

shared_str CSpaceRestrictionShape::name() const
{
    VERIFY(m_restrictor);
    return (m_restrictor->cName());
}

Fsphere CSpaceRestrictionShape::sphere() const
{
    Fsphere result;
    m_restrictor->Center(result.P);
    result.R = m_restrictor->Radius();
    return (result);
}
