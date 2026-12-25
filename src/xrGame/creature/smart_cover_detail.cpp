////////////////////////////////////////////////////////////////////////////
//	Module 		: smart_cover_detail.cpp
//	Created 	: 22.08.2007
//	Author		: Alexander Dudin
//	Description : detail namespace functions
////////////////////////////////////////////////////////////////////////////

#include "pch_script.h"
#include "creature/smart_cover_detail.h"

namespace smart_cover
{
constexpr pcstr s_enter_loophole_id = "<__ENTER__>";
constexpr pcstr s_exit_loophole_id  = "<__EXIT__>";

shared_str transform_vertex(shared_str const& vertex_id, bool const& in)
{
    if (vertex_id.size())
        return (vertex_id);

    if (in)
        return (s_enter_loophole_id);

    return (s_exit_loophole_id);
}
} // namespace smart_cover
