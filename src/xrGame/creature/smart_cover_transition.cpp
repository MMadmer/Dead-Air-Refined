////////////////////////////////////////////////////////////////////////////
//	Module 		: smart_cover_transition.cpp
//	Created 	: 20.12.2007
//	Author		: Alexander Dudin
//	Description : Transition class for smart_cover
////////////////////////////////////////////////////////////////////////////

#include "pch_script.h"
#include "creature/smart_cover_transition.hpp"
#include "creature/smart_cover_transition_animation.hpp"
#include "creature/smart_cover_entry.h"
#include "xrScriptEngine/script_engine.hpp"
#include "Common/object_broker.h"
#include "creature/smart_cover_transition_animation_inline.hpp"

namespace smart_cover::transitions
{
bool action::load(detail::entry const& source)
{
    m_precondition_functor = source.string("precondition_functor");
    if (source.has("precondition_params"))
        m_precondition_params = source.string("precondition_params");

    const auto animations = source.table("actions");
    if (!m_precondition_functor || !animations)
        return (false);

    for (detail::entry const& table : animations->tables())
    {
        const auto position = table.vector("position");
        const auto state = MonsterSpace::EBodyState(iFloor(table.number("body_state").value_or(-1.f)));
        if (!position || (state != MonsterSpace::eBodyStateCrouch && state != MonsterSpace::eBodyStateStand))
        {
            Msg("! %s is left out: an animation has a position and a body state", table.place().c_str());
            continue;
        }

        // A transition without the name of an animation is walked.
        const shared_str animation = table.has("animation") ? table.string("animation") : shared_str();
        m_animations.push_back(xr_new<animation_action>(*position, animation, state));
    }
    return (!m_animations.empty());
}

action::~action() { delete_data(m_animations); }
bool action::applicable() const
{
    luabind::functor<bool> functor;
    if (!GEnv.ScriptEngine->functor(m_precondition_functor.c_str(), functor))
    {
        if (!std::exchange(m_missing_functor_named, true))
            Msg("! A transition of a smart cover asks [%s], which is no function: it is not taken",
                m_precondition_functor.c_str());
        return (false);
    }

    return (functor(m_precondition_params.c_str()));
}

class body_state_predicate
{
    MonsterSpace::EBodyState m_body_state;

public:
    IC body_state_predicate(MonsterSpace::EBodyState const& body_state) : m_body_state(body_state) {}
    IC bool operator()(animation_action* animation_action) const
    {
        VERIFY(animation_action);

        return (m_body_state == animation_action->body_state());
    }
};

animation_action const& action::animation(MonsterSpace::EBodyState const& target_body_state) const
{
    Animations::const_iterator found =
        std::find_if(m_animations.begin(), m_animations.end(), body_state_predicate(target_body_state));

    if (found == m_animations.end())
    {
        Msg("! There is no animation which can transfer bot to body_state [%i], selecting random transition",
            target_body_state);
        return (animation());
    }

    return (**found);
}

animation_action const& action::animation() const { return *Random.pick(m_animations); }
} // namespace smart_cover::transitions
