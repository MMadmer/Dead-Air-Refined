////////////////////////////////////////////////////////////////////////////
//	Module 		: smart_cover_detail.h
//	Created 	: 17.08.2007
//	Author		: Alexander Dudin
//	Description : Smart cover auxillary namespace
////////////////////////////////////////////////////////////////////////////

#pragma once

namespace RestrictionSpace { struct CTimeIntrusiveBase; }

#ifndef SMART_COVER_DETAIL_H_INCLUDED
#define SMART_COVER_DETAIL_H_INCLUDED
#include "base/restriction_space.h"

namespace smart_cover
{
namespace detail
{
using intrusive_base_time = RestrictionSpace::CTimeIntrusiveBase;
class entry;
} // namespace detail

shared_str transform_vertex(shared_str const& vertex_id, bool const& in);
} // namespace smart_cover

#endif // SMART_COVER_DETAIL_H_INCLUDED
