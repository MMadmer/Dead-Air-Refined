#include "pch.hpp"
#include "AISpaceBase.hpp"
#include "Navigation/game_graph.h"
#include "Navigation/level_graph.h"
#include "Navigation/PatrolPath/patrol_path_storage.h"
#include "Navigation/graph_engine.h"
#include "Include/xrAPI/xrAPI.h"
#include "xrCore/Threading/TaskManager.hpp"


AISpaceBase::AISpaceBase() { GEnv.AISpace = this; }
AISpaceBase::~AISpaceBase()
{
    xr_delete(m_patrol_path_storage);
    DestroyGraphEngines();
    VERIFY(!m_game_graph);
    GEnv.AISpace = nullptr;
}

void AISpaceBase::CreateGraphEngines(u32 maxVertexCount)
{
    DestroyGraphEngines();
    m_graph_engine_vertex_count = maxVertexCount;
    m_worker_graph_engines.resize(TaskScheduler ? TaskScheduler->GetThreadsCount() : 1);
    m_graph_engine = xr_new<CGraphEngine>(maxVertexCount);
    m_worker_graph_engines.front() = m_graph_engine;
}

void AISpaceBase::DestroyGraphEngines()
{
    for (CGraphEngine*& graphEngine : m_worker_graph_engines)
        xr_delete(graphEngine);
    m_worker_graph_engines.clear();
    m_graph_engine = nullptr;
    m_graph_engine_vertex_count = 0;
}

void AISpaceBase::Load(const char* levelName)
{
    const CGameGraph::SLevel& currentLevel = game_graph().header().level(levelName);
    m_level_graph = xr_new<CLevelGraph>();
    game_graph().set_current_level(currentLevel.id());
    auto& crossHeader = cross_table().header();
    auto& levelHeader = level_graph().header();
    auto& gameHeader = game_graph().header();
    R_ASSERT2(crossHeader.level_guid() == levelHeader.guid(), "cross_table doesn't correspond to the AI-map");
    R_ASSERT2(crossHeader.game_guid() == gameHeader.guid(), "graph doesn't correspond to the cross table");
    u32 vertexCount = _max(gameHeader.vertex_count(), levelHeader.vertex_count());
    CreateGraphEngines(vertexCount);
    R_ASSERT2(currentLevel.guid() == levelHeader.guid(), "graph doesn't correspond to the AI-map");
    if (!xr_strcmp(currentLevel.name(), levelName))
        Validate(currentLevel.id());
    level_graph().level_id(currentLevel.id());
}

void AISpaceBase::Unload(bool reload)
{
    DestroyGraphEngines();
    xr_delete(m_level_graph);
    if (!reload && m_game_graph)
        CreateGraphEngines(game_graph().header().vertex_count());
}

void AISpaceBase::Initialize()
{
    VERIFY(!m_graph_engine);
    CreateGraphEngines(1024);
    VERIFY(!m_patrol_path_storage);
    m_patrol_path_storage = xr_new<CPatrolPathStorage>();
}

void AISpaceBase::Validate([[maybe_unused]] u32 levelId) const
{
}

void AISpaceBase::patrol_path_storage_raw(IReader& stream)
{
    xr_delete(m_patrol_path_storage);
    m_patrol_path_storage = xr_new<CPatrolPathStorage>();
    m_patrol_path_storage->load_raw(get_level_graph(), get_cross_table(), get_game_graph(), stream);
}

void AISpaceBase::patrol_path_storage(IReader& stream)
{
    xr_delete(m_patrol_path_storage);
    m_patrol_path_storage = xr_new<CPatrolPathStorage>();
    m_patrol_path_storage->load(stream);
}

void AISpaceBase::SetGameGraph(CGameGraph* gameGraph)
{
    if (gameGraph)
    {
        VERIFY(!m_game_graph);
        m_game_graph = gameGraph;
        CreateGraphEngines(game_graph().header().vertex_count());
    }
    else
    {
        VERIFY(m_game_graph);
        m_game_graph = nullptr;
        DestroyGraphEngines();
    }
}

CGraphEngine& AISpaceBase::graph_engine() const
{
    VERIFY(m_graph_engine);
    const size_t workerIndex = TaskManager::GetCurrentWorkerID();
    if (workerIndex >= m_worker_graph_engines.size())
        return *m_graph_engine;

    // Graph searches mutate scratch storage, so workers create isolated engines on first use.
    CGraphEngine*& workerGraphEngine = m_worker_graph_engines[workerIndex];
    if (!workerGraphEngine)
        workerGraphEngine = xr_new<CGraphEngine>(m_graph_engine_vertex_count);
    return *workerGraphEngine;
}

const CGameLevelCrossTable& AISpaceBase::cross_table() const { return game_graph().cross_table(); }
const CGameLevelCrossTable* AISpaceBase::get_cross_table() const
{
    return m_game_graph ? m_game_graph->get_cross_table() : nullptr;
}
