// Copyright (c) 2026 Grizzly
// Released under the MIT licence, see License.txt

#pragma once

#include "game_event.h"
#include "xrCommon/xr_vector.h"
#include "xrCore/net_utils.h"
#include "xrCore/Threading/Lock.hpp"

// The level is started over: from its last save on another level, or from the saved game that is named.
struct LevelRestart
{
    shared_str saved_game;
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
        std::variant<GameEvent, Packet, LevelRestart> said;
    };

    struct Messages
    {
        xr_vector<Message> list;
        xr_vector<u8> bytes;
    };

    Messages m_waiting;
    Lock m_lock;

    template <typename... Handlers>
    struct Overloads : Handlers...
    {
        using Handlers::operator()...;
    };

    Messages TakeAll();
    void Recycle(Messages&& messages);

public:
    void Push(const GameEvent& event, u32 place = 0);
    void Push(const LevelRestart& restart);
    void Push(const NET_Packet& packet, u32 place = 0);

    // Hands everything over, each to the handler of its kind, a packet ready to be read from its first byte. What comes
    // meanwhile waits for the next call.
    template <typename... Handlers>
    void Drain(Handlers... handlers)
    {
        const Overloads<Handlers...> handle{ handlers... };
        Messages messages = TakeAll();
        for (const Message& message : messages.list)
        {
            if (const Packet* const bytes = std::get_if<Packet>(&message.said))
            {
                NET_Packet packet;
                packet.construct(messages.bytes.data() + bytes->first, bytes->size);
                handle(packet);
            }
            else if (const GameEvent* const event = std::get_if<GameEvent>(&message.said))
                handle(*event);
            else
                handle(std::get<LevelRestart>(message.said));
        }
        Recycle(std::move(messages));
    }
};
