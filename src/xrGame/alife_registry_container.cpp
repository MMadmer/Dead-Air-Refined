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
} // namespace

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
