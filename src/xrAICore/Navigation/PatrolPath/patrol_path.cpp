////////////////////////////////////////////////////////////////////////////
//	Module 		: patrol_path.cpp
//	Created 	: 15.06.2004
//  Modified 	: 15.06.2004
//	Author		: Dmitriy Iassenev
//	Description : Patrol path
////////////////////////////////////////////////////////////////////////////

#include "pch.hpp"
#include "patrol_path.h"
#include "Common/LevelGameDef.h"

LPCSTR TEST_PATROL_PATH_NAME = "val_dogs_nest4_centre";

CPatrolPath::CPatrolPath([[maybe_unused]] shared_str name)
#ifdef DEBUG
    : m_name(name)
#endif
{}

CPatrolPath& CPatrolPath::load_raw(
    const CLevelGraph* level_graph, const CGameLevelCrossTable* cross, const CGameGraph* game_graph, IReader& stream)
{
    R_ASSERT(stream.find_chunk(WAYOBJECT_CHUNK_POINTS));
    const u32 vertex_count = u32(stream.fits(stream.r_u16(), sizeof(Fvector) + sizeof(u32) + sizeof(char)));
    for (u32 i = 0; i < vertex_count; ++i)
        add_vertex(CPatrolPoint(this).load_raw(level_graph, cross, game_graph, stream), i);

    R_ASSERT(stream.find_chunk(WAYOBJECT_CHUNK_LINKS));
    const u32 edge_count = u32(stream.fits(stream.r_u16(), 2 * sizeof(u16) + sizeof(float)));
    for (u32 i = 0; i < edge_count; ++i)
    {
        u16 vertex0 = stream.r_u16();
        u16 vertex1 = stream.r_u16();
        float probability = stream.r_float();
        if (vertex0 < vertex_count && vertex1 < vertex_count)
            add_edge(vertex0, vertex1, probability);
        else
            Msg("! A way joins the points %u and %u of %u", vertex0, vertex1, vertex_count);
    }

    return (*this);
}

CPatrolPath::~CPatrolPath() {}
#ifdef DEBUG
void CPatrolPath::load(IReader& stream)
{
    inherited::load(stream);
    vertex_iterator I = vertices().begin();
    vertex_iterator E = vertices().end();
    for (; I != E; ++I)
        (*I).second->data().path(this);
}
#endif
