// Copyright (c) 2026 Grizzly
// Released under the MIT licence, see License.txt

#include "StdAfx.h"
#include "alife_registry_container.h"
#include "alife_object_registry.h"
#include "alife_space.h"
#include "GameTask.h"
#include "xms_game.h"
#include "xrServer_Objects_ALife_Items.h"

namespace
{
// The format of a save has no contacts and no articles.
template <typename Registry>
constexpr bool IsSaved =
    !std::is_same_v<Registry, CKnownContactsRegistry> && !std::is_same_v<Registry, CEncyclopediaRegistry>;

template <typename Data>
size_t EntriesOf(const Data& data)
{
    if constexpr (requires { data.size(); })
        return data.size();
    else if constexpr (requires { data.Size(); })
        return data.Size();
    else if constexpr (requires { data.personal; })
        return data.personal.size() + data.communities.size();
    else
        return 1;
}

// A task that is given again and again leaves a finished one under its id every time, and nothing can name but the last.
size_t ForgetRepeated(vGameTasks& tasks)
{
    const size_t before = tasks.size();
    xr_set<shared_str> later;
    size_t kept = before;
    for (size_t i = before; i-- > 0;)
    {
        SGameTaskKey& key = tasks[i];
        const ETaskState state = key.game_task->GetTaskState();
        const bool is_last = later.insert(key.task_id).second;
        if (!is_last && (state == eTaskStateCompleted || state == eTaskStateFail))
            key.destroy();
        else
            tasks[--kept] = key;
    }
    tasks.erase(tasks.begin(), tasks.begin() + kept);
    return before - tasks.size();
}
} // namespace

void CALifeRegistryContainer::forget(const u16 id, const bool had_relations)
{
    get<CInfoPortionRegistry>().remove(id, true);
    if (!had_relations)
        return;

    get<CRelationRegistry>().remove_if([id](const u16 owner, RELATION_DATA& data) {
        data.personal.erase(id);
        return owner == id;
    });
}

size_t CALifeRegistryContainer::compact(const CALifeObjectRegistry& objects)
{
    // An item has no relations and knows nothing: what is kept about its id is somebody's who had the id before.
    const auto is_known = [&objects](const u16 id) {
        CSE_ALifeDynamicObject* object = objects.object(id, true);
        return object && !smart_cast<CSE_ALifeInventoryItem*>(object);
    };

    size_t entries = 0;
    const size_t infos = get<CInfoPortionRegistry>().remove_if(
        [&](const u16 owner, const KnownInfos&) { return !is_known(owner); });
    const size_t relations = get<CRelationRegistry>().remove_if([&](const u16 owner, RELATION_DATA& data) {
        if (!is_known(owner))
            return true;
        entries += std::erase_if(data.personal, [&](const auto& relation) { return !is_known(relation.first); });
        return false;
    });

    get<CMapLocationRegistry>().remove_if([&](u16, MapLocationList& locations) {
        entries += locations.RemoveIf(
            [&objects](const CMapLocation& location) { return !objects.object(location.ObjectID(), true); });
        return false;
    });
    get<CGameTaskRegistry>().remove_if([&](u16, vGameTasks& tasks) {
        entries += ForgetRepeated(tasks);
        for (const SGameTaskKey& key : tasks)
        {
            // its mark is gone with the object
            if (key.game_task->m_map_object_id != u16(-1) && !objects.object(key.game_task->m_map_object_id, true))
                key.game_task->RemoveMapLocations(true);
        }
        return false;
    });

    get<CGameNewsRegistry>().remove_if([&](u16, NewsLog& news) {
        entries += news.Trim();
        return false;
    });
    return infos + relations + entries;
}

void CALifeRegistryContainer::report()
{
    // in the order of the registries
    static constexpr pcstr Names[] = {"infos", "relations", "contacts", "articles", "news", "characters in use",
        "map locations", "tasks", "statistics"};
    static_assert(std::size(Names) == Count);
    size_t number = 0;
    AnyOf([&]<typename Registry>(Registry& registry) {
        size_t entries = 0;
        for (const auto& [owner, data] : registry.objects())
            entries += EntriesOf(data);

        CMemoryWriter bytes;
        if constexpr (IsSaved<Registry>)
            registry.Registry::save(bytes);
        Msg("- %-17s: %zu entries of %zu owners, %zu bytes in a save", Names[number++], entries, registry.objects().size(),
            size_t(bytes.tell()));
        return false;
    });
}

void CALifeRegistryContainer::load(IReader& file_stream)
{
    R_ASSERT2(file_stream.find_chunk(REGISTRY_CHUNK_DATA), "Can't find chunk REGISTRY_CHUNK_DATA!");
    AnyOf([&]<typename Registry>(Registry& registry) {
        if constexpr (IsSaved<Registry>)
        {
            Msg("~ Registry load %s at %zu", typeid(Registry).name(), size_t(file_stream.tell()));
            registry.Registry::load(file_stream);
        }
        return false;
    });
}

void CALifeRegistryContainer::save(IWriter& memory_stream)
{
    memory_stream.open_chunk(REGISTRY_CHUNK_DATA);
    AnyOf([&]<typename Registry>(Registry& registry) {
        // XMS: the quest tasks of a module are the module's data, kept out of .scop
        if constexpr (std::is_same_v<Registry, CGameTaskRegistry>)
            XmsSaves::SaveTaskRegistry(registry, memory_stream);
        else if constexpr (IsSaved<Registry>)
            registry.Registry::save(memory_stream);
        return false;
    });
    memory_stream.close_chunk();
}
