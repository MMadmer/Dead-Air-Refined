////////////////////////////////////////////////////////////////////////////
//	Module 		: smart_cover_loophole.cpp
//	Created 	: 16.08.2007
//	Author		: Alexander Dudin
//	Description : Loophole class for smart cover
////////////////////////////////////////////////////////////////////////////

#include "pch_script.h"

#include "creature/smart_cover_loophole.h"
#include "creature/smart_cover_entry.h"
#include "Common/object_broker.h"
#include "creature/smart_cover_detail.h"

namespace smart_cover
{
loophole::loophole(shared_str const& id) : m_id(id) {}

bool loophole::load(detail::entry const& source)
{
    const auto fov_position = source.vector("fov_position");
    const auto fov_direction = source.direction("fov_direction");
    const auto enter_direction = source.direction("enter_direction");
    const auto actions = source.table("actions");
    if (!fov_position || !fov_direction || !enter_direction || !actions)
        return (false);

    m_fov_position = *fov_position;
    m_fov_direction = *fov_direction;
    m_enter_direction = *enter_direction;

    // XXX: check for m_wVersion from CSE_SmartCover
    m_danger_fov_direction.set(0.f, 0.f, 1.f);
    if (source.has("danger_fov_direction"))
        m_danger_fov_direction = source.direction("danger_fov_direction").value_or(m_danger_fov_direction);
    else
        Msg("~ missing danger fov direction for loophole %s", m_id.c_str());

    for (detail::entry const& table : actions->tables())
    {
        if (!table.name())
        {
            Msg("! %s is left out: an action stands under its name", table.place().c_str());
            continue;
        }

        auto action = xr_make_unique<smart_cover::action>();
        if (!action->load(table))
            return (false);
        m_actions.insert_or_assign(table.name(), action.release());
    }

    // A loophole without actions is a place on the way to the others.
    m_usable = !m_actions.empty();
    if (!m_usable)
        return (true);

    const auto fov = source.number("fov", 0.f, 360.f);
    const auto range = source.number("range");
    if (!fov || !range)
        return (false);

    m_fov = deg2rad(*fov);
    m_range = *range;

    // XXX: check for m_wVersion from CSE_SmartCover
    if (source.has("danger_fov"))
        m_danger_fov = deg2rad(source.number("danger_fov", 0.f, 360.f).value_or(0.f));

    load_transitions(source);
    return (true);
}

loophole::~loophole()
{
    delete_data(m_actions);
    delete_data(m_transitions);
}

void loophole::load_transitions(detail::entry const& source)
{
    const auto transitions = source.table("transitions");
    if (!transitions)
        return;

    for (detail::entry const& table : transitions->tables())
    {
        const shared_str from = table.string("action_from");
        const shared_str to = table.string("action_to");
        const auto weight = table.number("weight");
        const auto animations = table.table("animations");
        TransitionData names = animations ? animations->strings() : TransitionData();
        if (!from || !to || !weight || names.empty())
        {
            Msg("! %s is left out: a transition has two actions, a weight and animations", table.place().c_str());
            continue;
        }

        const shared_str action_from = transform_vertex(from, true);
        const shared_str action_to = transform_vertex(to, false);

        if (!m_transitions.vertex(action_from))
            m_transitions.add_vertex(CGraphNoData(), action_from);

        if (!m_transitions.vertex(action_to))
            m_transitions.add_vertex(CGraphNoData(), action_to);

        m_transitions.add_edge(action_from, action_to, *weight);
        m_transitions.edge(action_from, action_to)->data() = std::move(names);
    }
}

smart_cover::action::Animations const* loophole::action_animations(
    shared_str const& action_id, shared_str const& animation_id) const
{
    const auto found = m_actions.find(action_id);
    return (found != m_actions.end() ? found->second->animations(animation_id) : nullptr);
}

loophole::TransitionData const* loophole::transition_animations(
    shared_str const& action_from, shared_str const& action_to) const
{
    TransitionGraph::CEdge const* edge =
        m_transitions.edge(transform_vertex(action_from, true), transform_vertex(action_to, false));
    return (edge ? &edge->data() : nullptr);
}
} // namespace smart_cover
