////////////////////////////////////////////////////////////////////////////
//	Module 		: smart_cover_action_inline.h
//	Created 	: 03.09.2007
//	Author		: Alexander Dudin
//	Description : Inline functions for action class
////////////////////////////////////////////////////////////////////////////

#ifndef SMART_COVER_ACTION_INLINE_H_INCLUDED
#define SMART_COVER_ACTION_INLINE_H_INCLUDED

namespace smart_cover
{
IC action::Animations const* action::animations(shared_str const& id) const
{
    AnimationList::const_iterator found = m_animations.find(id);
    return (found != m_animations.end() ? &found->second : nullptr);
}

} // namespace smart_cover

#endif // SMART_COVER_ACTION_INLINE_H_INCLUDED
