////////////////////////////////////////////////////////////////////////////
//	Module 		: smart_cover_description.cpp
//	Created 	: 16.08.2007
//	Author		: Alexander Dudin
//	Description : Smart cover description class
////////////////////////////////////////////////////////////////////////////

#include "pch_script.h"

#include "creature/smart_cover_description.h"
#include "xrScriptEngine/script_engine.hpp"
#include "Common/object_broker.h"
#include "creature/smart_cover_entry.h"
#include "creature/smart_cover_loophole.h"
#include "creature/smart_cover_transition.hpp"

template <typename _data_type, typename _edge_weight_type, typename _vertex_id_type, typename _edge_data_type>
IC void delete_data(const CGraphAbstract<_data_type, _edge_weight_type, _vertex_id_type, _edge_data_type>& graph_)
{
    using Graph = CGraphAbstract<_data_type, _edge_weight_type, _vertex_id_type, _edge_data_type>;

    Graph& graph = const_cast<Graph&>(graph_);

    using Vertices = typename Graph::VERTICES;
    using Edges = typename Graph::EDGES;

    Vertices& verts = graph.vertices();

    for (auto vi = verts.begin(); vi != verts.end(); ++vi)
    {
        typename Graph::CVertex* vert = (*vi).second;
        delete_data(vert->data());

        Edges& edges = const_cast<Edges&>(vert->edges());
        for (auto ei = edges.begin(); ei != edges.end(); ++ei)
        {
            typename Graph::CEdge& edge = (*ei);
            delete_data(edge.data());
        }
    }
}

namespace smart_cover
{
description::description(shared_str const& table_id) : m_table_id(table_id)
{
    const xr_string place = xr_string("smart_covers.descriptions.") + table_id.c_str();
    luabind::object table;
    if (!GEnv.ScriptEngine->function_object(place.c_str(), table, LUA_TTABLE))
    {
        Msg("! There is no smart cover [%s]", place.c_str());
        return;
    }

    const detail::entry source(table, table_id, place);
    load_loopholes(source);
    load_transitions(source);
    process_loopholes();
}

void description::load_loopholes(detail::entry const& source)
{
    const auto loopholes = source.table("loopholes");
    if (!loopholes)
        return;

    for (detail::entry const& table : loopholes->tables())
    {
        const shared_str id = table.string("id");
        if (!id.size() || get_loophole(id))
        {
            Msg("! %s is left out: a loophole has an id of its own", table.place().c_str());
            continue;
        }

        auto loophole = xr_make_unique<smart_cover::loophole>(id);
        if (loophole->load(table))
            m_loopholes.push_back(loophole.release());
        else
            Msg("! %s is left out: the loophole [%s] cannot be read", table.place().c_str(), id.c_str());
    }
}

void description::load_transitions(detail::entry const& source)
{
    const auto transitions = source.table("transitions");
    if (!transitions)
        return;

    // An empty name is the world: where the way in begins and the way out ends.
    const auto known = [this](shared_str const& id) { return (id && (!id.size() || get_loophole(id))); };

    for (detail::entry const& table : transitions->tables())
    {
        const shared_str from = table.string("vertex0");
        const shared_str to = table.string("vertex1");
        const auto weight = table.number("weight");
        if (!known(from) || !known(to) || !weight)
        {
            Msg("! %s is left out: a transition has a weight and leads between loopholes of its cover, not [%s] -> [%s]",
                table.place().c_str(), from ? from.c_str() : "", to ? to.c_str() : "");
            continue;
        }

        const shared_str vertex_0_id = transform_vertex(from, true);
        const shared_str vertex_1_id = transform_vertex(to, false);

        if (!m_transitions.vertex(vertex_0_id))
            m_transitions.add_vertex(CGraphNoData(), vertex_0_id);

        if (!m_transitions.vertex(vertex_1_id))
            m_transitions.add_vertex(CGraphNoData(), vertex_1_id);

        m_transitions.add_edge(vertex_0_id, vertex_1_id, *weight);
        load_actions(table, m_transitions.edge(vertex_0_id, vertex_1_id)->data());
    }
}

void description::load_actions(detail::entry const& source, ActionsList& result)
{
    const auto actions = source.table("actions");
    if (!actions)
        return;

    for (detail::entry const& table : actions->tables())
    {
        auto action = xr_make_unique<transitions::action>();
        if (action->load(table))
            result.push_back(action.release());
        else
            Msg("! %s is left out: an action has a condition and animations", table.place().c_str());
    }
}

void description::process_loopholes()
{
    bool enterable = false, exitable = false, usable = false;
    for (loophole* current : m_loopholes)
    {
        current->enterable(m_transitions.edge(transform_vertex("", true), current->id()) != nullptr);
        current->exitable(m_transitions.edge(current->id(), transform_vertex("", false)) != nullptr);

        enterable |= current->enterable();
        exitable |= current->exitable();
        usable |= current->usable();
    }

    if (!enterable || !exitable || !usable)
        Msg("! smart cover [%s] has no loophole to%s%s%s", m_table_id.c_str(), enterable ? "" : " enter by",
            exitable ? "" : " leave by", usable ? "" : " act in");
}

description::~description()
{
    delete_data(m_loopholes);
    delete_data(m_transitions);
}

loophole const* description::get_loophole(shared_str const& loophole_id) const
{
    class id_predicate
    {
        shared_str m_id;

    public:
        IC id_predicate(shared_str const& id) : m_id(id) {}
        IC bool operator()(smart_cover::loophole const* loophole) const
        {
            return (m_id._get() == loophole->id()._get());
        }
    };

    Loopholes::const_iterator found = std::find_if(m_loopholes.begin(), m_loopholes.end(), id_predicate(loophole_id));
    if (found != m_loopholes.end())
        return (*found);

    return (nullptr);
}
} // namespace smart_cover
