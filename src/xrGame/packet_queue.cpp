// Copyright (c) 2026 Grizzly
// Released under the MIT licence, see License.txt

#include "StdAfx.h"
#include "packet_queue.h"

namespace
{
// A level's start puts every object of the world through the queue; the memory of that moment is not kept.
constexpr size_t kept_capacity = 256 * 1024;
} // namespace

void PacketQueue::Push(const NET_Packet& packet)
{
    const u32 size = packet.B.count;
    const u8* const header = reinterpret_cast<const u8*>(&size);

    ScopeLock guard{ &m_lock };
    m_bytes.insert(m_bytes.end(), header, header + sizeof(size));
    m_bytes.insert(m_bytes.end(), packet.B.data, packet.B.data + size);
}

xr_vector<u8> PacketQueue::TakeAll()
{
    ScopeLock guard{ &m_lock };
    return std::exchange(m_bytes, {});
}

void PacketQueue::Recycle(xr_vector<u8>&& bytes)
{
    if (bytes.capacity() > kept_capacity)
        return;
    bytes.clear();
    ScopeLock guard{ &m_lock };
    if (m_bytes.empty() && m_bytes.capacity() < bytes.capacity())
        m_bytes.swap(bytes);
}

size_t PacketQueue::Read(const xr_vector<u8>& bytes, size_t at, NET_Packet& packet)
{
    u32 size;
    std::memcpy(&size, bytes.data() + at, sizeof(size));
    at += sizeof(size);
    std::memcpy(packet.B.data, bytes.data() + at, size);
    packet.B.count = size;
    packet.r_pos = 0;
    return at + size;
}
