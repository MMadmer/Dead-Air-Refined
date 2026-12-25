////////////////////////////////////////////////////////////////////////////
//	Module 		: smart_cover_description.h
//	Created 	: 16.08.2007
//	Author		: Alexander Dudin
//	Description : Smart cover description class
////////////////////////////////////////////////////////////////////////////

#pragma once

#include "creature/smart_cover_detail.h"

namespace smart_cover::detail { class entry; }

#ifndef SMART_COVER_DESCRIPTION_H_INCLUDED
#define SMART_COVER_DESCRIPTION_H_INCLUDED

#include "Common/Noncopyable.hpp"
#include "creature/smart_cover_detail.h"
#include "xrAICore/Navigation/graph_abstract.h"

namespace smart_cover
{
class loophole;
class object;

namespace transitions
{
class action;
}

class description final : private Noncopyable, public detail::intrusive_base_time
{
public:
    using Loopholes = xr_vector<loophole*>;
    using Action = smart_cover::transitions::action;
    using ActionsList = xr_vector<Action*>;
    using TransitionGraph = CGraphAbstract<CGraphNoData, float, shared_str, ActionsList>;

private:
    Loopholes m_loopholes;
    TransitionGraph m_transitions;
    shared_str m_table_id;

public:
    description(shared_str const& table_id);
    ~description();
    IC shared_str const& table_id() const;
    IC Loopholes const& loopholes() const;
    IC TransitionGraph const& transitions() const;
    loophole const* get_loophole(shared_str const& loophole_id) const;

private:
    void load_loopholes(detail::entry const& source);
    void load_transitions(detail::entry const& source);
    void load_actions(detail::entry const& source, ActionsList& result);
    void process_loopholes();
};

} // namespace smart_cover

#include "creature/smart_cover_description_inline.h"

#endif // SMART_COVER_DESCRIPTION_H_INCLUDED
