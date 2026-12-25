////////////////////////////////////////////////////////////////////////////
//	Module 		: space_restrictor_inline.h
//	Created 	: 17.08.2004
//  Modified 	: 17.08.2004
//	Author		: Dmitriy Iassenev
//	Description : Space restrictor inline functions
////////////////////////////////////////////////////////////////////////////

#pragma once

#include "xrServerEntities/restriction_space.h"

IC CSpaceRestrictor::CSpaceRestrictor() { m_space_restrictor_type = RestrictionSpace::eRestrictorTypeNone; }
IC RestrictionSpace::ERestrictorTypes CSpaceRestrictor::restrictor_type() const
{
    return RestrictionSpace::ERestrictorTypes(m_space_restrictor_type);
}
