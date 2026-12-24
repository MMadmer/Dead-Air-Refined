////////////////////////////////////////////////////////////////////////////
//	Module 		: space_restriction_shape_inline.h
//	Created 	: 17.08.2004
//  Modified 	: 27.08.2004
//	Author		: Dmitriy Iassenev
//	Description : Space restriction shape inline functions
////////////////////////////////////////////////////////////////////////////

#pragma once

// The border is built on first border() request, not here: build_border walks every level-graph
// vertex inside the shape bounds, most restrictors are never queried, and the eager build
// dominated restrictor spawn cost. The base border() already calls initialize() on demand.
IC CSpaceRestrictionShape::CSpaceRestrictionShape(CSpaceRestrictor* space_restrictor, bool default_restrictor)
{
    m_default = default_restrictor;
    m_initialized = false;

    VERIFY(space_restrictor);
    m_restrictor = space_restrictor;
}

IC bool CSpaceRestrictionShape::shape() const { return (true); }
IC bool CSpaceRestrictionShape::default_restrictor() const { return (m_default); }
