// Copyright (c) 2026 Grizzly
// Released under the MIT licence, see License.txt

#pragma once

#include "xrCommon/xr_vector.h"
#include "xrCore/net_utils.h"
#include "xrCore/Threading/Lock.hpp"

// Packets in the order they came, in one block of memory: a packet takes the bytes it holds, not a whole NET_Packet.
class PacketQueue
{
    xr_vector<u8> m_bytes;
    Lock m_lock;

    xr_vector<u8> TakeAll();
    void Recycle(xr_vector<u8>&& bytes);
    static size_t Read(const xr_vector<u8>& bytes, size_t at, NET_Packet& packet);

public:
    void Push(const NET_Packet& packet);

    // Hands over every packet there is, each ready to be read from its first byte. What comes meanwhile waits for the
    // next call.
    template <typename Handler>
    void Drain(Handler&& handle)
    {
        xr_vector<u8> bytes = TakeAll();
        NET_Packet packet;
        for (size_t at = 0; at < bytes.size();)
        {
            at = Read(bytes, at, packet);
            handle(packet);
        }
        Recycle(std::move(bytes));
    }
};
