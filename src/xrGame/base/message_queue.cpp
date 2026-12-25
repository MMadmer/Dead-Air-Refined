// Copyright (c) 2026 Grizzly
// Released under the MIT licence, see License.txt

#include "StdAfx.h"
#include "base/message_queue.h"

#include <algorithm>
#include "base/game_event.h"

namespace
{
// A level's start puts every object of the world through the queue; the memory of that moment is not kept.
constexpr size_t kept_bytes = 256 * 1024;
constexpr size_t kept_messages = 4 * 1024;
} // namespace

void MessageQueue::Push(const GameEvent& event, u32 place)
{
    ScopeLock guard{ &m_lock };
    Add(place, event);
}

void MessageQueue::Push(const SpawnNotice& spawn)
{
    ScopeLock guard{ &m_lock };
    Add(0, spawn);
}

void MessageQueue::Push(const LevelRestart& restart)
{
    ScopeLock guard{ &m_lock };
    Add(0, restart);
}

void MessageQueue::Push(const NET_Packet& packet, u32 place)
{
    ScopeLock guard{ &m_lock };
    xr_vector<u8>& bytes = m_waiting.bytes;
    Add(place, Packet{ u32(bytes.size()), packet.B.count });
    bytes.insert(bytes.end(), packet.B.data, packet.B.data + packet.B.count);
}

MessageQueue::Messages MessageQueue::TakeAll()
{
    Messages messages;
    {
        ScopeLock guard{ &m_lock };
        std::swap(messages, m_waiting);
        std::swap(m_waiting, m_spare);
    }
    const auto order = [](const Message& message) { return std::pair(message.place, message.turn); };
    if (!std::ranges::is_sorted(messages.list, {}, order))
        std::ranges::sort(messages.list, {}, order);
    return messages;
}

void MessageQueue::Recycle(Messages&& messages)
{
    messages.bytes.clear();
    messages.list.clear();
    const size_t bytes = messages.bytes.capacity();
    const size_t list = messages.list.capacity();

    ScopeLock guard{ &m_lock };
    if (bytes <= kept_bytes && bytes > m_spare.bytes.capacity())
        m_spare.bytes.swap(messages.bytes);
    if (list <= kept_messages && list > m_spare.list.capacity())
        m_spare.list.swap(messages.list);
}
