////////////////////////////////////////////////////////////////////////////
//	Module 		: alife_spawn_registry.cpp
//	Created 	: 15.01.2003
//  Modified 	: 12.05.2004
//	Author		: Dmitriy Iassenev
//	Description : ALife spawn registry
////////////////////////////////////////////////////////////////////////////

#include "StdAfx.h"
#include "alife/alife_spawn_registry.h"
#include "alife/server_entity_loading.h"
#include "alife/xms_game.h"
#include "Common/object_broker.h"
#include "base/ai_space.h"
#include "xrAICore/Navigation/game_graph.h"
#include "alife/server_entity_wrapper.h"
#include "alife/xrServer_Object_Base.h"
#include "alife/xrServer_Objects_ALife.h"

CALifeSpawnRegistry::CALifeSpawnRegistry(LPCSTR section)
{
    m_spawn_name = "";
}

CALifeSpawnRegistry::~CALifeSpawnRegistry()
{
    if (m_file)
        FS.r_close(m_file);
}

void CALifeSpawnRegistry::save(IWriter& memory_stream)
{
    memory_stream.open_chunk(SPAWN_CHUNK_DATA);

    memory_stream.open_chunk(0);
    memory_stream.w_stringZ(m_spawn_name);
    memory_stream.w(&header().guid(), sizeof(header().guid()));
    memory_stream.close_chunk();

    // A spawn's update is empty in the format of a save: what is left are the chunks' headers, made once.
    memory_stream.open_chunk(1);
    memory_stream.w(m_save_update_words.data(), m_save_update_words.size() * sizeof(u32));
    memory_stream.close_chunk();

    memory_stream.close_chunk();
}

void CALifeSpawnRegistry::load(IReader& file_stream, LPCSTR game_name)
{
    R_ASSERT(FS.exist(game_name));

    IReader *chunk, *chunk0;
    Msg("* Loading spawn registry...");
    R_ASSERT2(file_stream.find_chunk(SPAWN_CHUNK_DATA), "Cannot find chunk SPAWN_CHUNK_DATA!");
    chunk0 = file_stream.open_chunk(SPAWN_CHUNK_DATA);

    xrGUID guid;
    chunk = chunk0->open_chunk(0);
    R_ASSERT2(chunk, "Corrupted save: SPAWN_CHUNK_DATA carries no chunk 0 with the spawn name");
    chunk->r_stringZ(m_spawn_name);
    chunk->r(&guid, sizeof(guid));
    chunk->close();

    string_path file_name;
    bool file_exists = !!FS.exist(file_name, "$game_spawn$", m_spawn_name.c_str(), ".spawn");
    R_ASSERT3(file_exists, "Can't find spawn file:", m_spawn_name.c_str());

    VERIFY(!m_file);
    m_file = FS.r_open(file_name);
    load(*m_file, &guid);

    chunk0->close();
}

void CALifeSpawnRegistry::load(LPCSTR spawn_name)
{
    Msg("* Loading spawn registry...");
    m_spawn_name = spawn_name;
    string_path file_name;
    R_ASSERT3(FS.exist(file_name, "$game_spawn$", m_spawn_name.c_str(), ".spawn"), "Can't find spawn file:", m_spawn_name.c_str());

    VERIFY(!m_file);
    m_file = FS.r_open(file_name);
    load(*m_file);
}

static bool ignore_save_incompatibility() { return (!!strstr(Core.Params, "-ignore_save_incompatibility")); }
void CALifeSpawnRegistry::load(IReader& file_stream, xrGUID* save_guid)
{
    IReader* chunk;
    chunk = file_stream.open_chunk(0);
    m_header.load(*chunk);
    chunk->close();
    R_ASSERT2(!save_guid || (*save_guid == header().guid()) || ignore_save_incompatibility(),
        "Saved game doesn't correspond to the spawn : DELETE SAVED GAME!");

    chunk = file_stream.open_chunk(1);
    load_spawns(*chunk);
    chunk->close();

    chunk = file_stream.open_chunk(2);
    load_data(m_artefact_spawn_positions, *chunk);
    chunk->close();

    chunk = file_stream.open_chunk(3);
    R_ASSERT2(chunk, "Spawn version mismatch - REBUILD SPAWN!");
    ai().patrol_path_storage(*chunk);
    chunk->close();

    chunk = file_stream.open_chunk(4);
    R_ASSERT2(chunk, "Spawn version mismatch - REBUILD SPAWN!");

    // XMS P5: module levels join the graph here; base ids and guid unchanged
    VERIFY(!m_game_graph);
    const auto read_table = [this](u32 level_id) { return read_cross_table(level_id); };
    if (xr_vector<u8> composed; XmsGame::ComposeGameGraph(*chunk, composed))
    {
        IReader graph(composed.data(), composed.size());
        m_game_graph = std::make_unique<CGameGraph>(graph, read_table);
    }
    else
    {
        chunk->rewind();
        m_game_graph = std::make_unique<CGameGraph>(*chunk, read_table);
    }
    chunk->close();
    ai().SetGameGraph(m_game_graph.get());

    R_ASSERT2((header().graph_guid() == ai().game_graph().header().guid()) || ignore_save_incompatibility(),
        "Spawn doesn't correspond to the graph : REBUILD SPAWN!");

    // module spawn layers go on top of the untouched base file; the derived
    // indices below pick the added vertices up automatically
    xms_compose();

    build_story_spawns();

    build_root_spawns();

    Msg("* %d spawn points are successfully loaded", m_spawns.vertex_count());
}

namespace
{
// The bytes of the packed chunks, which stay when the readers that unpacked them are closed.
using UnpackedChunks = xr_vector<xr_vector<u8>>;

xr_vector<u8>& keep_unpacked(const IReader& chunk, UnpackedChunks& unpacked)
{
    const u8* const bytes = static_cast<const u8*>(chunk.pointer());
    return unpacked.emplace_back(bytes, bytes + chunk.elapsed());
}

// A chunk of a spawn point. The bytes of one that is not packed are left where they are.
IReader spawn_point_chunk(IReader& stream, const u32 id, UnpackedChunks& unpacked)
{
    bool packed = false;
    const size_t size = stream.find_chunk(id, &packed);
    R_ASSERT2(size, "The spawn file is damaged: a spawn point lacks a part of its record");
    if (!packed)
        return IReader(stream.pointer(), size);
    IReader* const chunk = stream.open_chunk(id);
    xr_vector<u8>& kept = keep_unpacked(*chunk, unpacked);
    chunk->close();
    return IReader(kept.data(), kept.size());
}
} // namespace

void CALifeSpawnRegistry::load_spawns(IReader& stream)
{
    UnpackedChunks unpacked;
    ServerEntityLoading loading;
    xr_vector<ALife::_SPAWN_ID> ids;

    // Of a point: its id, then its entity's spawn packet and update packet, a chunk each.
    IReader* points = stream.open_chunk(1);
    R_ASSERT2(points, "The spawn file is damaged: it has no spawn points");
    u32 number;
    for (IReader* point = points->open_chunk_iterator(number); point; point = points->open_chunk_iterator(number, point))
    {
        void* bytes = point->pointer();
        const size_t size = point->elapsed();
        // The iterator closes the point at its next step.
        if (number & CFS_CompressMark)
            bytes = keep_unpacked(*point, unpacked).data();
        IReader record(bytes, size);
        ids.push_back(spawn_point_chunk(record, 0, unpacked).r_u16());
        IReader entity = spawn_point_chunk(record, 1, unpacked);
        IReader spawn = spawn_point_chunk(entity, 0, unpacked);
        IReader update = spawn_point_chunk(entity, 1, unpacked);
        loading.add(spawn, update);
    }

    loading.run();
    for (u32 index = 0; index < loading.count(); ++index)
    {
        CSE_Abstract* entity = loading.take(index);
        R_ASSERT3(entity, "Can't create entity.", loading.section(index).c_str());
        m_spawns.add_vertex(xr_new<CServerEntityWrapper>(entity), ids[index]);
    }
    points->close();
    Msg("* %u spawn points are made in %.1f ms and read in %.1f ms", loading.count(), loading.made_ms(), loading.read_ms());

    // What a point brings with it: the point, how many the others are, and each of them with its weight.
    IReader* links = stream.open_chunk(2);
    if (!links)
        return;
    while (!links->eof())
    {
        const ALife::_SPAWN_ID from = links->r_u16();
        for (u32 left = links->r_u32(); left; --left)
        {
            const ALife::_SPAWN_ID to = links->r_u16();
            m_spawns.add_edge(from, to, links->r_float());
        }
    }
    links->close();
}

xr_vector<u8> CALifeSpawnRegistry::read_cross_table(const u32 level_id)
{
    xr_vector<u8> table;
    if (!XmsGame::ComposedCrossTable(level_id, table))
    {
        // Another level under the same registry: the file is opened again.
        if (!m_file)
        {
            string_path file_name;
            FS.update_path(file_name, "$game_spawn$", m_spawn_name.c_str(), ".spawn");
            m_file = FS.r_open(file_name);
        }
        IReader* graph = m_file->open_chunk(4);
        table = CGameGraph::read_cross_table(*graph, level_id);
        graph->close();
    }
    if (m_file)
        FS.r_close(m_file);
    return table;
}

void CALifeSpawnRegistry::build_root_spawns()
{
    m_temp0.clear();
    m_temp1.clear();

    {
        SPAWN_GRAPH::const_vertex_iterator I = m_spawns.vertices().begin();
        SPAWN_GRAPH::const_vertex_iterator E = m_spawns.vertices().end();
        for (; I != E; ++I)
            m_temp0.push_back((*I).second->vertex_id());
    }

    {
        SPAWN_GRAPH::const_vertex_iterator I = m_spawns.vertices().begin();
        SPAWN_GRAPH::const_vertex_iterator E = m_spawns.vertices().end();
        for (; I != E; ++I)
        {
            SPAWN_GRAPH::const_iterator i = (*I).second->edges().begin();
            SPAWN_GRAPH::const_iterator e = (*I).second->edges().end();
            for (; i != e; ++i)
                m_temp1.push_back((*i).vertex_id());
        }
    }

    process_spawns(m_temp0);
    process_spawns(m_temp1);

    m_spawn_roots.resize(m_temp0.size() + m_temp1.size());
    xr_vector<ALife::_SPAWN_ID>::iterator I =
        std::set_difference(m_temp0.begin(), m_temp0.end(), m_temp1.begin(), m_temp1.end(), m_spawn_roots.begin());

    m_spawn_roots.erase(I, m_spawn_roots.end());
}

void CALifeSpawnRegistry::build_story_spawns()
{
    m_save_update_words.clear();
    m_save_update_words.reserve(m_spawns.vertex_count() * 2);

    SPAWN_GRAPH::const_vertex_iterator I = m_spawns.vertices().begin();
    SPAWN_GRAPH::const_vertex_iterator E = m_spawns.vertices().end();
    for (; I != E; ++I)
    {
        m_save_update_words.emplace_back(static_cast<u32>((*I).second->vertex_id()));
        m_save_update_words.emplace_back(0);

        CSE_ALifeObject* object = smart_cast<CSE_ALifeObject*>(&(*I).second->data()->object());
        VERIFY(object);
        if (object->m_spawn_story_id == INVALID_SPAWN_STORY_ID)
            continue;

        m_spawn_story_ids.insert_or_assign(object->m_spawn_story_id, (*I).first);
    }
}
