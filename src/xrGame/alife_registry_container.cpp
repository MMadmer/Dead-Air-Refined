// Copyright (c) 2026 Grizzly
// Released under the MIT licence, see License.txt

#include "StdAfx.h"
#include "alife_registry_container.h"
#include "alife_space.h"
#include "xms_game.h"

namespace
{
// The format of a save has no contacts and no articles.
template <typename Registry>
constexpr bool IsSaved =
    !std::is_same_v<Registry, CKnownContactsRegistry> && !std::is_same_v<Registry, CEncyclopediaRegistry>;

// The actor's log grows for as long as a game is played and is written whole into every save.
constexpr size_t MaxLoadedNews = 1000;

// Answers false when there is no registry of that number left to save.
bool SaveRegistry(CALifeRegistryContainer& container, IWriter& writer, const u32 number)
{
    u32 index = 0;
    return container.AnyOf([&]<typename Registry>(Registry& registry) {
        if constexpr (IsSaved<Registry>)
        {
            if (index++ == number)
            {
                // XMS: the quest tasks of a module are the module's data, kept out of .scop
                if constexpr (std::is_same_v<Registry, CGameTaskRegistry>)
                    XmsSaves::SaveTaskRegistry(registry, writer);
                else
                    registry.Registry::save(writer);
                return true;
            }
        }
        return false;
    });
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

size_t CALifeRegistryContainer::compact(const std::function<bool(u16)>& is_known)
{
    size_t entries = 0;
    const size_t infos = get<CInfoPortionRegistry>().remove_if(
        [&](const u16 owner, const KNOWN_INFO_VECTOR&) { return !is_known(owner); });
    const size_t relations = get<CRelationRegistry>().remove_if([&](const u16 owner, RELATION_DATA& data) {
        if (!is_known(owner))
            return true;
        entries += std::erase_if(data.personal, [&](const auto& relation) { return !is_known(relation.first); });
        return false;
    });

    get<CGameNewsRegistry>().remove_if([&](u16, GAME_NEWS_VECTOR& news) {
        if (news.size() > MaxLoadedNews)
        {
            entries += news.size() - MaxLoadedNews;
            news.erase(news.begin(), news.end() - MaxLoadedNews);
        }
        return false;
    });
    return infos + relations + entries;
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
    SaveState state;
    begin_save(memory_stream, state);
    while (!continue_save(memory_stream, state, flt_max))
    {
    }
}

void CALifeRegistryContainer::begin_save(IWriter& memory_stream, SaveState& state)
{
    state = {};
    memory_stream.open_chunk(REGISTRY_CHUNK_DATA);
    state.initialized = true;
}

bool CALifeRegistryContainer::continue_save(IWriter& memory_stream, SaveState& state, float budgetMilliseconds)
{
    if (!state.initialized)
        return false;
    if (state.completed)
        return true;
    if (!(budgetMilliseconds > 0.f))
        return false;

    const bool unlimitedBudget = budgetMilliseconds == flt_max;
    CTimer budgetTimer;
    if (!unlimitedBudget)
        budgetTimer.Start();

    while (SaveRegistry(*this, memory_stream, state.phase))
    {
        ++state.phase;
        if (!unlimitedBudget && budgetTimer.GetElapsed_sec() * 1000.f >= budgetMilliseconds)
            return false;
    }

    memory_stream.close_chunk();
    state.completed = true;
    return true;
}
