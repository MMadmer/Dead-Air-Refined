////////////////////////////////////////////////////////////////////////////
//	Module 		: alife_story_registry.cpp
//	Created 	: 02.06.2004
//  Modified 	: 02.06.2004
//	Author		: Dmitriy Iassenev
//	Description : ALife story registry
////////////////////////////////////////////////////////////////////////////

#include "StdAfx.h"
#include "alife/alife_story_registry.h"
#include "alife/xrServer_Objects_ALife.h"
#include "xrAICore/Navigation/game_graph.h"

CALifeStoryRegistry::~CALifeStoryRegistry() {}
void CALifeStoryRegistry::add(ALife::_STORY_ID id, CSE_ALifeDynamicObject* object, bool no_assert)
{
    if (id == INVALID_STORY_ID)
        return;

    auto I = m_objects.find(id);
    if (I != m_objects.end())
    {
        R_ASSERT2(no_assert, "Specified story object is already in the Story registry!");
        return;
    }

    m_objects.insert(std::make_pair(id, object));
}
