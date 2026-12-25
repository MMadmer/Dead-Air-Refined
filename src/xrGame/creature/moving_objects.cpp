////////////////////////////////////////////////////////////////////////////
//	Module 		: moving_objects.cpp
//	Created 	: 27.03.2007
//  Modified 	: 27.03.2007
//	Author		: Dmitriy Iassenev
//	Description : moving objects
////////////////////////////////////////////////////////////////////////////

#include "StdAfx.h"
#include "object/moving_objects.h"
#include "base/ai_space.h"
#include "xrAICore/Navigation/level_graph.h"
#include "creature/moving_object.h"

moving_objects::moving_objects() : m_tree(nullptr) {}
moving_objects::~moving_objects() { xr_delete(m_tree); }
void moving_objects::on_level_load()
{
    xr_delete(m_tree);
    m_tree = xr_new<TREE>(
        ai().level_graph().header().box(), ai().level_graph().header().cell_size() * .5f);
}

void moving_objects::register_object(moving_object* moving_object)
{
    VERIFY(m_tree);
    m_tree->insert(moving_object);
}

void moving_objects::unregister_object(moving_object* moving_object)
{
    VERIFY(m_tree);
    m_tree->remove(moving_object);
}

void moving_objects::on_object_move(moving_object* moving_object)
{
    VERIFY(m_tree);

    m_tree->remove(moving_object);

    moving_object->update_position();

    m_tree->insert(moving_object);
}
