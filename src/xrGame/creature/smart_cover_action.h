////////////////////////////////////////////////////////////////////////////
//	Module 		: smart_cover_action.h
//	Created 	: 16.08.2007
//	Author		: Alexander Dudin
//	Description : Action class for smart cover
////////////////////////////////////////////////////////////////////////////

namespace smart_cover::detail { class entry; }

#ifndef SMART_COVER_ACTION_H_INCLUDED
#define SMART_COVER_ACTION_H_INCLUDED

#include "Common/Noncopyable.hpp"
#include "creature/smart_cover_detail.h"
#include "xrCommon/xr_flat_map.h"

namespace smart_cover
{
class action final : private Noncopyable
{
private:
    class animation_predicate
    {
    public:
        IC bool operator()(shared_str const& lhs, shared_str const& rhs) const { return (lhs._get() < rhs._get()); }
    };

public:
    using Animations = xr_vector<shared_str>;
    using AnimationList = xr_flat_map<shared_str, Animations, animation_predicate>;

private:
    AnimationList m_animations;

public:
    bool load(detail::entry const& source);
    // Null when the action has none under the name, never an empty list.
    IC Animations const* animations(shared_str const& id) const;
};

} // namespace smart_cover

#include "creature/smart_cover_action_inline.h"

#endif // SMART_COVER_ACTION_H_INCLUDED
