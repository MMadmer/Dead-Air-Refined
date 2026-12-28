// Copyright (c) 2026 Grizzly
// Released under the MIT licence, see License.txt
#include "StdAfx.h"
#include "alife/save_catalog.h"

#include "base/ai_space.h"
#include "alife/alife_object_registry.h"
#include "alife/alife_simulator.h"
#include "alife/alife_spawn_registry.h"
#include "alife/alife_time_manager.h"
#include "alife/save_files.h"
#include "alife/saved_group.h"
#include "alife/saved_world.h"
#include "xrAICore/Navigation/game_graph.h"
#include "xrAssets/Lane.h"
#include "alife/xrServer_Objects_ALife_Monsters.h"

#include <mutex>
#include <optional>
#include <string>
#include "alife/alife_simulator_base.h"
#include "alife/xrServer_Objects_ALife.h"
#include "base/xrServer_Space.h"

extern LPCSTR alife_section;

namespace SaveCatalog
{
namespace
{
using GraphPtr = std::shared_ptr<const CGameGraph>;

// The game graph of a spawn file no running game has: kept for the next save of it.
std::mutex s_reading_graph;
std::string s_graph_name;
GraphPtr s_graph;

GraphPtr graph_of(const std::string& spawn, const pcstr path)
{
    const std::lock_guard reading(s_reading_graph);
    if (s_graph && s_graph_name == spawn)
        return s_graph;

    IReader* file = FS.r_open(path);
    if (!file)
        return nullptr;
    s_graph.reset();
    if (IReader* const chunk = file->open_chunk(4))
    {
        s_graph = std::make_shared<const CGameGraph>(*chunk, nullptr);
        s_graph_name = spawn;
        chunk->close();
    }
    FS.r_close(file);
    return s_graph;
}

// The spawn file of the running game; empty when none runs.
std::string running_spawn()
{
    if (!ai().get_alife() || !ai().alife().initialized() || !ai().get_game_graph())
        return {};
    const pcstr name = ai().alife().spawns().get_spawn_name().c_str();
    return name ? name : "";
}

// The next who asks for the line has it read again.
constexpr u64 kUnread = u64(-1);
struct Entry
{
    u64 size{kUnread};
    s64 modified{};
    Assets::Ticket coming;
    Line line;
};

// None and `refused`: a save gets its names now, or another program holds the file.
std::optional<SavedWorld::Start> read_start(const std::string& path, bool& refused)
{
    const SaveFiles::Still still(std::try_to_lock);
    const Platform::FileMapping file = still ? Platform::FileMapping(path.c_str()) : Platform::FileMapping();
    refused = !file;
    return SavedWorld::read_start({file.data(), file.size()});
}

class LineWork final : public Assets::Work
{
public:
    LineWork(std::string path, std::shared_ptr<Entry> entry)
        : m_path(std::move(path)), m_running(running_spawn()), m_entry(std::move(entry))
    {
    }

    void load() override
    {
        m_start = read_start(m_path, m_refused);
        if (!m_start || m_start->spawn == m_running)
            return;
        string_path path;
        m_has_graph = FS.exist(path, "$game_spawn$", m_start->spawn.c_str(), ".spawn");
        if (m_has_graph)
            m_graph = graph_of(m_start->spawn, path);
    }

    bool finish() override
    {
        Line& line = m_entry->line;
        line.time = CALifeTimeManager(alife_section).game_time();
        if (!m_start)
        {
            if (m_refused)
                m_entry->size = kUnread;
            return true;
        }
        IReader record(m_start->actor.data(), m_start->actor.size());
        CSE_ALifeDynamicObject* object = CALifeObjectRegistry::get_object(record);
        if (const auto* const actor = smart_cast<const CSE_ALifeCreatureActor*>(object))
        {
            line.known = true;
            line.time = m_start->time;
            line.health = actor->get_health();
            const CGameGraph* const graph = m_start->spawn == running_spawn() ? &ai().game_graph() : m_graph.get();
            const bool found = graph && find_level(*graph, actor->m_tGraphID);
            // The levels of a module are in the graph of a running game alone, and a graph that has gone with its game is
            // read by the next work. Where there is no spawn file another look finds nothing.
            if (!found && m_has_graph)
                m_entry->size = kUnread;
        }
        if (object)
            F_entity_Destroy(object);
        return true;
    }

private:
    bool find_level(const CGameGraph& graph, const GameGraph::_GRAPH_ID place)
    {
        if (!graph.valid_vertex_id(place))
            return false;
        Line& line = m_entry->line;
        line.level = graph.vertex(place)->level_id();
        line.level_name = graph.header().level_exist(line.level) ? graph.header().level(line.level).name().c_str() :
                                                                   StringTable().translate("ui_st_error").c_str();
        return true;
    }

    std::string m_path;
    std::string m_running;
    std::shared_ptr<Entry> m_entry;
    std::optional<SavedWorld::Start> m_start;
    GraphPtr m_graph;
    bool m_has_graph{true};
    bool m_refused{};
};

// The names in small letters: the game does not tell them apart.
xr_unordered_map<std::string, std::shared_ptr<Entry>> s_entries;

std::string key_of(const std::string_view save_name)
{
    std::string key(save_name);
    xr_strlwr(key.data());
    return key;
}

std::shared_ptr<Entry> ask(const std::string& save_name, const Assets::Priority priority)
{
    const std::string key = key_of(save_name);
    const std::string path = SavedGroups::find(save_name.c_str());
    const auto info = path.empty() ? std::nullopt : Platform::file_info(path.c_str());
    if (!info)
    {
        s_entries.erase(key);
        return nullptr;
    }
    std::shared_ptr<Entry>& entry = s_entries[key];
    if (!entry || entry->size != info->size || entry->modified != info->modified)
    {
        if (entry)
            Assets::lane().drop(entry->coming);
        entry = std::make_shared<Entry>();
        entry->size = info->size;
        entry->modified = info->modified;
        entry->coming = Assets::lane().add(std::make_unique<LineWork>(path, entry), {priority});
    }
    return entry;
}
} // namespace

Line line(const pcstr save_name)
{
    const std::shared_ptr<Entry> entry = ask(save_name ? save_name : "", Assets::Priority::Blocking);
    if (!entry)
    {
        Line none;
        none.time = CALifeTimeManager(alife_section).game_time();
        return none;
    }
    Assets::lane().finish_now(entry->coming);
    return entry->line;
}

std::optional<Line> line_if_read(const std::string_view save_name)
{
    const std::string key = key_of(save_name);
    if (!s_entries.contains(key) && !ask(std::string(save_name), Assets::Priority::Visible))
        return Line{};
    const auto it = s_entries.find(key);
    const Entry& entry = *it->second;
    if (Assets::lane().raise(entry.coming, {Assets::Priority::Visible}))
        return std::nullopt;
    // Its file could not be opened: the save is being written, and is asked for anew.
    if (entry.size == kUnread && !entry.line.known)
    {
        s_entries.erase(it);
        return std::nullopt;
    }
    return entry.line;
}

bool is_there(const pcstr save_name)
{
    const std::string path = SavedGroups::find(save_name);
    bool refused = false;
    return !path.empty() && read_start(path, refused);
}

void expect(const std::string_view save_name)
{
    if (!s_entries.contains(key_of(save_name)))
        ask(std::string(save_name), Assets::Priority::Prefetch);
}

void changed(const std::string_view save_name)
{
    s_entries.erase(key_of(save_name));
    ask(std::string(save_name), Assets::Priority::Prefetch);

    // The game that has written it has the graph itself.
    const std::unique_lock reading(s_reading_graph, std::try_to_lock);
    if (reading && s_graph && s_graph_name == running_spawn())
        s_graph.reset();
}

void relist()
{
    FS.get_path("$game_saves$")->m_Flags.set(FS_Path::flNeedRescan, true);
    FS.rescan_pathes();
}
} // namespace SaveCatalog
