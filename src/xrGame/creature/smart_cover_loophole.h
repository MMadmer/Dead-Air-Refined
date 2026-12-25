////////////////////////////////////////////////////////////////////////////
//	Module 		: smart_cover_loophole.h
//	Created 	: 16.08.2007
//	Author		: Alexander Dudin
//	Description : Loophole class for smart cover
////////////////////////////////////////////////////////////////////////////

#pragma once

#include "creature/smart_cover_action.h"

namespace smart_cover::detail { class entry; }

#ifndef SMART_COVER_LOOPHOLE_H_INCLUDED
#define SMART_COVER_LOOPHOLE_H_INCLUDED

#include "Common/Noncopyable.hpp"
#include "creature/smart_cover_detail.h"
#include "xrCommon/xr_flat_map.h"
#include "xrAICore/Navigation/graph_abstract.h"
#include "creature/smart_cover_action.h"

namespace smart_cover
{
class object;

class loophole final : private Noncopyable
{
private:
    class action_predicate
    {
    public:
        IC bool operator()(shared_str const& lhs, shared_str const& rhs) const { return (lhs._get() < rhs._get()); }
    };

public:
    using ActionList = xr_flat_map<shared_str, action*, action_predicate>;
    using TransitionData = xr_vector<shared_str>;
    using Animations = smart_cover::action::Animations;
    using TransitionGraph = CGraphAbstract<CGraphNoData, float, shared_str, TransitionData>;

private:
    TransitionGraph m_transitions;
    ActionList m_actions;
    Fvector m_fov_position;
    Fvector m_fov_direction;
    Fvector m_danger_fov_direction;
    Fvector m_enter_direction;
    shared_str m_id;
    float m_fov{};
    float m_danger_fov{};
    float m_range{};
    bool m_enterable{};
    bool m_usable{};
    bool m_exitable{};

public:
    loophole(shared_str const& id);
    ~loophole();
    // Whether the table says all a loophole cannot do without; the log names what it does not say.
    bool load(detail::entry const& source);
    IC shared_str const& id() const;
    IC float const& range() const;
    IC float const& fov() const;
    IC float const& danger_fov() const;
    IC Fvector const& fov_position() const;
    IC Fvector const& fov_direction() const;
    IC Fvector const& danger_fov_direction() const;
    IC Fvector const& enter_direction() const;
    IC ActionList const& actions() const;
    IC bool const& enterable() const;
    IC void enterable(bool value);
    IC bool const& usable() const;
    IC bool const& exitable() const;
    IC void exitable(bool value);
    // Null when the description has none, never an empty list.
    Animations const* action_animations(shared_str const& action_id, shared_str const& animation_id) const;
    TransitionData const* transition_animations(shared_str const& action_from, shared_str const& action_to) const;
    IC bool is_action_available(shared_str const& action_id) const;

private:
    void load_transitions(detail::entry const& source);
};

} // namespace smart_cover

#include "creature/smart_cover_loophole_inline.h"

#endif // SMART_COVER_LOOPHOLE_H_INCLUDED
