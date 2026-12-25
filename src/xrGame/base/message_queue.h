// Copyright (c) 2026 Grizzly
// Released under the MIT licence, see License.txt

#pragma once

#include "base/game_event.h"
#include "xrCommon/xr_vector.h"
#include "xrCore/net_utils.h"
#include "xrCore/Threading/Lock.hpp"

// The level is started over: from its last save on another level, or from the saved game that is named.
struct LevelRestart
{
    shared_str saved_game;
};

// The level is to make the object of a server's entity. The ticket is the announcement's own: an entity that is gone, or
// was announced again, has another. One that somebody has asked for is made at once, any other in its turn.
struct SpawnNotice
{
    u16 id;
    bool at_once;
    u32 ticket;
};

// What is said from any thread and heard by one, in the order it was said: events as they are, a packet as the bytes it
// holds in one block of memory. A speaker whose moment depends on the machine gives his place: the lower is heard first.
class MessageQueue
{
    struct Packet
    {
        u32 first;
        u32 size;
    };

    struct Message
    {
        u32 place;
        u32 turn; // among all that wait
        std::variant<GameEvent, Packet, SpawnNotice, LevelRestart> said;
    };

    struct Messages
    {
        xr_vector<Message> list;
        xr_vector<u8> bytes;
    };

    Messages m_waiting;
    Messages m_spare; // the memory of what was heard, for what is said next
    Lock m_lock;

    template <typename... Handlers>
    struct Overloads : Handlers...
    {
        using Handlers::operator()...;
    };

    template <typename Said>
    void Add(u32 place, const Said& said)
    {
        m_waiting.list.push_back({ place, u32(m_waiting.list.size()), said });
    }

    Messages TakeAll();
    void Recycle(Messages&& messages);

    template <typename Handle, typename Said>
    static void Say(const Handle& handle, const Said& said, xr_vector<u8>& bytes)
    {
        if constexpr (std::is_same_v<Said, Packet>)
        {
            NET_Packet packet;
            packet.construct(bytes.data() + said.first, said.size);
            if constexpr (std::is_invocable_v<const Handle&, NET_Packet&>)
                handle(packet);
            else
                FATAL("A packet nobody hears");
        }
        else if constexpr (std::is_invocable_v<const Handle&, const Said&>)
            handle(said);
        else
            FATAL("A message nobody hears");
    }

public:
    void Push(const GameEvent& event, u32 place = 0);
    void Push(const SpawnNotice& spawn);
    void Push(const LevelRestart& restart);
    void Push(const NET_Packet& packet, u32 place = 0);

    // Hands everything over, each to the handler of its kind, a packet ready to be read from its first byte. What comes
    // meanwhile waits for the next call. A kind that has no handler is not said to this queue.
    template <typename... Handlers>
    void Drain(Handlers... handlers)
    {
        const Overloads<Handlers...> handle{ handlers... };
        Messages messages = TakeAll();
        for (const Message& message : messages.list)
            std::visit([&](const auto& said) { Say(handle, said, messages.bytes); }, message.said);
        Recycle(std::move(messages));
    }
};
