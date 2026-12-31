////////////////////////////////////////////////////////////////////////////
//	Module 		: patrol_path_storage.cpp
//	Created 	: 15.06.2004
//  Modified 	: 15.06.2004
//	Author		: Dmitriy Iassenev
//	Description : Patrol path storage
////////////////////////////////////////////////////////////////////////////

#include "pch.hpp"
#include "patrol_path_storage.h"
#include "patrol_path.h"
#include "patrol_point.h"
#include "xrAICore/Navigation/level_graph.h"
#include "Common/LevelGameDef.h"

// The registry may hold the same CPatrolPath* under several keys: add_alias_if_exist()
// maps an extra name onto an existing object, and such an entry references rather than
// owns it. delete_data() frees every pair in turn, so the allocator receives the same
// block twice. Collect the pointers, deduplicate, then delete each exactly once.
void CPatrolPathStorage::destroy_registry()
{
    xr_vector<CPatrolPath*> owned;
    owned.reserve(m_registry.size());
    for (const auto& it : m_registry)
        if (it.second)
            owned.push_back(it.second);

    std::sort(owned.begin(), owned.end());
    owned.erase(std::unique(owned.begin(), owned.end()), owned.end());

    for (CPatrolPath* path : owned)
        xr_delete(path);

    m_registry.clear();
    m_runtime.clear();
}

CPatrolPathStorage::~CPatrolPathStorage() { destroy_registry(); }
void CPatrolPathStorage::load_raw(
    const CLevelGraph* level_graph, const CGameLevelCrossTable* cross, const CGameGraph* game_graph, IReader& stream)
{
    IReader* chunk = stream.open_chunk(WAY_PATROLPATH_CHUNK);

    if (!chunk)
        return;

    u32 chunk_iterator;
    for (IReader* sub_chunk = chunk->open_chunk_iterator(chunk_iterator); sub_chunk;
         sub_chunk = chunk->open_chunk_iterator(chunk_iterator, sub_chunk))
    {
        R_ASSERT(sub_chunk->find_chunk(WAYOBJECT_CHUNK_VERSION));
        R_ASSERT(sub_chunk->r_u16() == WAYOBJECT_VERSION);
        R_ASSERT(sub_chunk->find_chunk(WAYOBJECT_CHUNK_NAME));

        shared_str patrol_name;
        sub_chunk->r_stringZ(patrol_name);
        VERIFY3(m_registry.find(patrol_name) == m_registry.end(), "Duplicated patrol path found", patrol_name.c_str());
        m_registry.insert_or_assign(
            patrol_name, &(xr_new<CPatrolPath>(patrol_name))->load_raw(level_graph, cross, game_graph, *sub_chunk)
		);
    }

    chunk->close();
}

void CPatrolPathStorage::load(IReader& stream)
{
    IReader* chunk = stream.open_chunk(0);
    R_ASSERT2(chunk, "The ways have no count");
    const u32 size = chunk->r_u32();
    chunk->close();

    // destroy_registry(), not clear(): the registry holds owning pointers. There is no
    // leak today because AISpaceBase always recreates the storage before load(), but this
    // keeps ownership consistent with the destructor should load() ever run twice.
    destroy_registry();

    xr_string repeated;
    chunk = stream.open_chunk(1);
    R_ASSERT2(chunk, "The ways are not in the file");
    for (u32 i = 0; i < size; ++i)
    {
        std::pair<shared_str, CPatrolPath*> pair{};

        IReader* chunk1 = chunk->open_chunk(i);
        if (!chunk1)
        {
            Msg("! The file has %u ways of %u", i, size);
            break;
        }
        IReader* chunk2 = chunk1->open_chunk(0);
        R_ASSERT2(chunk2, "A way has no name");
        load_data(pair.first, *chunk2);
        chunk2->close();

        chunk2 = chunk1->open_chunk(1);
        R_ASSERT2(chunk2, "A way has no points");
        load_data(pair.second, *chunk2);
        chunk2->close();

        chunk1->close();

        // Dead Air's data does hold a name twice: the later path takes the place of the earlier one, which nobody else
        // knows of, because every path loaded here is a new one.
        CPatrolPath* displaced = nullptr;

        const_iterator I = m_registry.find(pair.first);
        if (I != m_registry.end())
        {
            repeated.append(repeated.empty() ? "" : ", ").append(pair.first.c_str());
            displaced = I->second;
        }

        m_registry.insert_or_assign(pair.first, pair.second);

        if (displaced && displaced != pair.second)
            xr_delete(displaced);
    }

    chunk->close();
    if (!repeated.empty())
        Msg("* patrol paths given twice under one name, the later one is taken: %s", repeated.c_str());
}

void CPatrolPathStorage::save(IWriter& stream)
{
    stream.open_chunk(0);
    stream.w_u32(u32(m_registry.size()));
    stream.close_chunk();

    stream.open_chunk(1);

    PATROL_REGISTRY::iterator I = m_registry.begin();
    PATROL_REGISTRY::iterator E = m_registry.end();
    for (int i = 0; I != E; ++I, ++i)
    {
        stream.open_chunk(i);

        stream.open_chunk(0);
        save_data((*I).first, stream);
        stream.close_chunk();

        stream.open_chunk(1);
        save_data((*I).second, stream);
        stream.close_chunk();

        stream.close_chunk();
    }

    stream.close_chunk();
}

bool CPatrolPathStorage::runtime(shared_str patrol_name) const
{
    return std::find(m_runtime.begin(), m_runtime.end(), patrol_name) != m_runtime.end();
}

bool CPatrolPathStorage::set_runtime_point(shared_str patrol_name, const Fvector& position, float max_snap,
    const CLevelGraph* level_graph, const CGameLevelCrossTable* cross, const CGameGraph* game_graph)
{
    if (!level_graph || !cross || !game_graph || !patrol_name.size())
        return false;

    // The navmesh decides where a stalker can stand. An exact hit first; a
    // crate on a table or an item in the grass is off the mesh by a little, so
    // the nearest cell is the honest destination - within reason.
    // (with no current vertex to start from, vertex() tries the exact cell and
    // falls back to the nearest one)
    const u32 vertex_id = level_graph->vertex(u32(-1), position);
    if (!level_graph->valid_vertex_id(vertex_id))
        return false;
    if (level_graph->distance(vertex_id, position) > max_snap)
        return false;

    const_iterator it = patrol_paths().find(patrol_name);
    if (it != patrol_paths().end())
    {
        // a name the level shipped is never ours to move
        if (!runtime(patrol_name))
            return false;
        CPatrolPath* path = it->second;
        CPatrolPath::CVertex* point = path->vertex(0);
        if (!point)
            return false;
        point->data(CPatrolPoint(level_graph, cross, game_graph, path, position, vertex_id, 0, "wp00"));
        return true;
    }

    CPatrolPath* path = xr_new<CPatrolPath>(patrol_name);
    path->add_vertex(CPatrolPoint(level_graph, cross, game_graph, path, position, vertex_id, 0, "wp00"), 0);
    m_registry.insert_or_assign(patrol_name, path);
    m_runtime.push_back(patrol_name);
    return true;
}

bool CPatrolPathStorage::set_runtime_path(shared_str patrol_name, const xr_vector<RuntimePoint>& points,
    const xr_vector<RuntimeLink>& links, float max_snap, const CLevelGraph* level_graph,
    const CGameLevelCrossTable* cross, const CGameGraph* game_graph)
{
    if (!level_graph || !cross || !game_graph || !patrol_name.size() || points.empty())
        return false;
    // a shipped path is never ours; a runtime one may be walked right now
    if (patrol_paths().find(patrol_name) != patrol_paths().end())
        return false;

    xr_vector<u32> vertex_ids;
    vertex_ids.reserve(points.size());
    for (const RuntimePoint& p : points)
    {
        const u32 vertex_id = level_graph->vertex(u32(-1), p.position);
        if (!level_graph->valid_vertex_id(vertex_id) || level_graph->distance(vertex_id, p.position) > max_snap)
            return false;
        vertex_ids.push_back(vertex_id);
    }

    CPatrolPath* path = xr_new<CPatrolPath>(patrol_name);
    for (u32 i = 0; i < points.size(); ++i)
    {
        const RuntimePoint& p = points[i];
        path->add_vertex(CPatrolPoint(level_graph, cross, game_graph, path, p.position, vertex_ids[i], p.flags,
                             p.name.size() ? p.name : shared_str("wp")),
            i);
    }
    for (const RuntimeLink& link : links)
        if (link.from < points.size() && link.to < points.size() && link.from != link.to)
            path->add_edge(link.from, link.to, link.weight);
    m_registry.insert_or_assign(patrol_name, path);
    m_runtime.push_back(patrol_name);
    return true;
}

const CPatrolPath* CPatrolPathStorage::add_alias_if_exist(shared_str patrol_name, shared_str duplicate_name)
{
    const_iterator it = patrol_paths().find(patrol_name);
    if (it == patrol_paths().end())
        return nullptr;

    // The alias entry references the path, it does not own it (see destroy_registry).
    // Keep the pointer, not the iterator: emplace can reallocate the underlying vector.
    CPatrolPath* path = it->second;
    m_registry.insert_or_assign(duplicate_name, path);
    return path;
}
