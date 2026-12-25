// Copyright (c) 2026 Grizzly
// Released under the MIT licence, see License.txt
//
// What happens to an object of the level. CLevel::Post changes the server's side of it at once (xrServer::Apply) and
// leaves what the object itself has to hear for the next round of messages (CGameObject::OnEvent). A script says the
// same with an M_EVENT packet, which is read into an event at the door.
#pragma once

#include "Hit.h"

#include <optional>
#include <variant>
#include "xrServerEntities/restriction_space.h"
#include "xrEngine/Feel_Touch.h"

class NET_Packet;

namespace RestrictionSpace
{
enum ERestrictorTypes : u32;
}

struct GameEvent
{
    // The other object of the event: what is taken, bought, carried elsewhere, eaten or attached, the holder the player
    // gets into, the killer, the victim.
    struct Object
    {
        u16 id;
    };

    // An item its owner lets go of, or a rocket he launches.
    struct Release
    {
        u16 item;
        bool just_before_destroy{};
        std::optional<Fvector> position; // where the player's item is put, in place of the drop
    };

    struct ItemToSlot
    {
        u16 item;
        u16 slot;
    };

    struct Slot
    {
        u16 slot;
    };

    // What the player's keys do to what is in the hands.
    struct Action
    {
        u16 command;
        u32 flags;
        s32 zoom_seed;
        s32 shot_seed;
    };

    // The state of an item in the hands; the two last are a weapon's.
    struct ItemState
    {
        u8 state;
        u8 sub_state{};
        u8 next_ammo{u8(-1)}; // none
    };

    struct ZoneState
    {
        u8 state;
    };

    struct Blast
    {
        u16 initiator;
        Fvector position;
        Fvector normal;
    };

    struct Info
    {
        shared_str id;
        bool known;
    };

    struct SlotsBlock
    {
        u16 slots;
        bool blocked;
    };

    struct SprintBlock
    {
        s8 change;
    };

    struct Place
    {
        Fvector position;
    };

    // A model, an upgrade, the section of an addon.
    struct Name
    {
        shared_str name;
    };

    struct BoxStatus
    {
        bool can_take;
        bool closed;
        shared_str tip;
    };

    struct CorpseStatus
    {
        bool can_take;
        bool closed;
    };

    struct Money
    {
        u32 amount;
    };

    struct Teleport
    {
        u16 game_vertex;
        u32 level_vertex;
        Fvector position;
    };

    struct Restriction
    {
        u16 restrictor;
        RestrictionSpace::ERestrictorTypes type;
    };

    struct Restrictions
    {
        RestrictionSpace::ERestrictorTypes type;
    };

    using Payload = std::variant<std::monostate, Object, Release, ItemToSlot, Slot, Action, ItemState, ZoneState, Blast,
        Info, SlotsBlock, SprintBlock, Place, Name, BoxStatus, CorpseStatus, Money, Teleport, Restriction, Restrictions,
        SHit>;

    u16 type; // GE_* or GEG_*: it says which payload there is
    u16 dest; // whom it happens to
    Payload payload{};

    template <typename T>
    [[nodiscard]] const T& as() const
    {
        const T* const value = std::get_if<T>(&payload);
        R_ASSERT3(value, "The event carries another payload than its type says", make_string("type %u", type).c_str());
        return *value;
    }

    // A hit on its way: who dealt it is found by the id when it lands.
    [[nodiscard]] static GameEvent Hit(u16 target, const SHit& hit);

    // What a script wrote after the M_EVENT of its packet; nothing if the game has no such event.
    [[nodiscard]] static std::optional<GameEvent> Read(NET_Packet& packet);
};
