////////////////////////////////////////////////////////////////////////////
//	Module 		: smart_cover_action.cpp
//	Created 	: 16.08.2007
//	Author		: Alexander Dudin
//	Description : Action class for smart cover
////////////////////////////////////////////////////////////////////////////

#include "pch_script.h"
#include "creature/smart_cover_action.h"
#include "creature/smart_cover_entry.h"

bool smart_cover::action::load(detail::entry const& source)
{
    const auto animations = source.table("animations");
    if (!animations)
        return (false);

    for (detail::entry const& list : animations->tables())
    {
        Animations names = list.strings();
        if (list.name() && !names.empty())
            m_animations.insert_or_assign(list.name(), std::move(names));
        else
            Msg("! %s is left out: animations are a list of strings under a name", list.place().c_str());
    }
    return (true);
}
