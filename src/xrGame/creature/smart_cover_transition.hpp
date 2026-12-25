////////////////////////////////////////////////////////////////////////////
//	Module 		: smart_cover_transition.hpp
//	Created 	: 20.12.2007
//	Author		: Alexander Dudin
//	Description : Transition class for smart_cover
////////////////////////////////////////////////////////////////////////////

#include "base/ai_monster_space.h"

#ifndef SMART_COVER_TRANSITION_HPP_INCLUDED
#define SMART_COVER_TRANSITION_HPP_INCLUDED
#include "Common/Noncopyable.hpp"

namespace MonsterSpace
{
enum EBodyState : u32;
}; // namespace MonsterSpace

namespace smart_cover
{
namespace detail
{
class entry;
} // namespace detail

namespace transitions
{
class animation_action;

class action final : private Noncopyable
{
public:
    using Animations = xr_vector<animation_action*>;

private:
    shared_str m_precondition_functor;
    shared_str m_precondition_params;
    Animations m_animations;
    mutable bool m_missing_functor_named{};

public:
    ~action();
    // Whether the table names its condition and has an animation; the log names what it does not say.
    bool load(detail::entry const& source);
    bool applicable() const;
    animation_action const& animation() const;
    animation_action const& animation(MonsterSpace::EBodyState const& target_body_state) const;
    IC Animations const& animations() const { return m_animations; };
};

} // namespace transitions
} // namespace smart_cover

#endif // SMART_COVER_TRANSITION_HPP_INCLUDED
