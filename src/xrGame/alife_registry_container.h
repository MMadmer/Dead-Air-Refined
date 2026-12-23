// Copyright (c) 2026 Grizzly
// Released under the MIT licence, see License.txt

#pragma once

#include "InfoPortionDefs.h"
#include "PdaMsg.h"
#include "encyclopedia_article_defs.h"
#include "character_info_defs.h"
#include "relation_registry_defs.h"
#include "GameTaskDefs.h"
#include "game_news.h"
#include "map_location_list.h"
#include "actor_statistic_defs.h"
#include "alife_abstract_registry.h"

#include <functional>

// What the simulation remembers by the id of whom it is about.
using CInfoPortionRegistry = CALifeAbstractRegistry<u16, KNOWN_INFO_VECTOR>; // the infos everybody knows
using CRelationRegistry = CALifeAbstractRegistry<u16, RELATION_DATA>; // the relations of everybody
using CKnownContactsRegistry = CALifeAbstractRegistry<u16, TALK_CONTACT_VECTOR>; // whom the actor talked to
using CEncyclopediaRegistry = CALifeAbstractRegistry<u16, ARTICLE_VECTOR>; // the articles the actor knows
using CGameNewsRegistry = CALifeAbstractRegistry<u16, GAME_NEWS_VECTOR>; // the news the actor received
using CSpecificCharacterRegistry = CALifeAbstractRegistry<shared_str, int>; // the characters that are in use

template <typename... Registries>
struct CALifeRegistrySet : Registries...
{
    template <typename Registry>
    static constexpr bool Contains = (std::is_same_v<Registry, Registries> || ...);

    // Calls `visitor` with every registry in the order they are listed, until one call answers true.
    template <typename Visitor>
    bool AnyOf(Visitor&& visitor)
    {
        return (visitor(static_cast<Registries&>(*this)) || ...);
    }
};

// The order of the list is the order of the registries in a save.
using CALifeRegistries =
    CALifeRegistrySet<CInfoPortionRegistry, CRelationRegistry, CKnownContactsRegistry, CEncyclopediaRegistry,
        CGameNewsRegistry, CSpecificCharacterRegistry, CMapLocationRegistry, CGameTaskRegistry, CActorStatisticRegistry>;

class CALifeRegistryContainer final : public CALifeRegistries
{
public:
    struct SaveState
    {
        u32 phase{};
        bool initialized{};
        bool completed{};
    };

    template <typename Registry>
    [[nodiscard]] Registry& get()
    {
        static_assert(Contains<Registry>, "The container has no such registry");
        return *this;
    }

    // An object that leaves the simulation gives its id back, and the next one to get it is somebody else: what the
    // object knew, how it felt about others and how others felt about it goes with it.
    void forget(u16 id, bool had_relations);
    // For a game that is loaded: the same for every id `is_known` refuses, and the actor's log keeps its newest entries.
    // Returns the number of records dropped.
    size_t compact(const std::function<bool(u16)>& is_known);

    void load(IReader& file_stream) override;
    void save(IWriter& memory_stream) override;
    void begin_save(IWriter& memory_stream, SaveState& state);
    [[nodiscard]] bool continue_save(IWriter& memory_stream, SaveState& state, float budgetMilliseconds);
};
