// Copyright (c) 2026 Grizzly
// Released under the MIT licence, see License.txt

#include "StdAfx.h"
#include "message_queue.h"

namespace
{
// A level's start puts every object of the world through the queue; the memory of that moment is not kept.
constexpr size_t kept_bytes = 256 * 1024;
constexpr size_t kept_messages = 4 * 1024;
} // namespace

void MessageQueue::Push(const GameEvent& event, u32 place)
{
    ScopeLock guard{ &m_lock };
    m_waiting.list.push_back({ place, event });
}

void MessageQueue::Push(const SpawnNotice& spawn)
{
    ScopeLock guard{ &m_lock };
    m_waiting.list.push_back({ 0, spawn });
}

void MessageQueue::Push(const LevelRestart& restart)
{
    ScopeLock guard{ &m_lock };
    m_waiting.list.push_back({ 0, restart });
}

void MessageQueue::Push(const NET_Packet& packet, u32 place)
{
    ScopeLock guard{ &m_lock };
    xr_vector<u8>& bytes = m_waiting.bytes;
    m_waiting.list.push_back({ place, Packet{ u32(bytes.size()), packet.B.count } });
    bytes.insert(bytes.end(), packet.B.data, packet.B.data + packet.B.count);
}

MessageQueue::Messages MessageQueue::TakeAll()
{
    Messages messages;
    {
        ScopeLock guard{ &m_lock };
        std::swap(messages, m_waiting);
    }
    const auto earlier = [](const Message& a, const Message& b) { return a.place < b.place; };
    if (!std::is_sorted(messages.list.begin(), messages.list.end(), earlier))
        std::stable_sort(messages.list.begin(), messages.list.end(), earlier);
    return messages;
}

void MessageQueue::Recycle(Messages&& messages)
{
    if (messages.bytes.capacity() > kept_bytes || messages.list.capacity() > kept_messages)
        return;
    messages.bytes.clear();
    messages.list.clear();

    ScopeLock guard{ &m_lock };
    if (m_waiting.list.empty() && m_waiting.list.capacity() < messages.list.capacity())
        std::swap(m_waiting, messages);
}
