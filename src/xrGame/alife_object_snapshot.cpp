// Copyright (c) 2026 Grizzly
// Released under the MIT licence, see License.txt
#include "StdAfx.h"
#include "alife_object_snapshot.h"

#include "alife_object_registry.h"
#include "xms_game.h"
#include "xrCore/Threading/ParallelFor.hpp"
#include "xrServerEntities/alife_space.h"
#include "xrServerEntities/xrMessages.h"

#include <mutex>
#include "xrServerEntities/xrServer_Object_Base.h"
#include "xrServerEntities/xrServer_Objects_ALife.h"

namespace
{
constexpr u32 AllIds = u32(std::numeric_limits<ALife::_OBJECT_ID>::max()) + 1;
constexpr ALife::_OBJECT_ID NoParent = std::numeric_limits<ALife::_OBJECT_ID>::max();
// What one thread takes at a time.
constexpr u32 IdsOfPart = 256;

enum class Kept : u8
{
    No, // no such object as well
    Yes,
    AskScript,
};

struct Entry
{
    size_t offset{};
    u32 size{}; // none: the game thread writes the object
    u32 lane{};
    Kept kept{};
    bool root{};
    bool has_children{};
    bool taken{};
};

// The two packets of an object, each behind its length.
void write_packet(CMemoryWriter& stream, const NET_Packet& packet)
{
    memory_writer_write_packet(stream, u16(packet.B.count), packet.B.data);
}

void write_update(CMemoryWriter& stream, CSE_ALifeDynamicObject& object, NET_Packet& packet)
{
    packet.w_begin(M_UPDATE);
    object.UPDATE_Write(packet);
    write_packet(stream, packet);
}
} // namespace

ALifeObjectSnapshot::ALifeObjectSnapshot(const CALifeObjectRegistry& registry)
{
    // A thread of the scheduler has a lane of its own. Others help while they wait and share the last one, by turns.
    const size_t shared = TaskScheduler->GetThreadsCount();
    std::mutex shared_in_use;
    m_lanes = std::make_unique<CMemoryWriter[]>(shared + 1);
    const auto lane_of_thread = [shared] { return u32(std::min(TaskManager::GetCurrentWorkerID(), shared)); };

    // Read once before the threads do: it is worked out by the first who asks.
    script_server_object_version();

    xr_vector<Entry> entries(AllIds);
    xr_parallel_for("save: objects", TaskRange<u32>(0, AllIds, IdsOfPart), [&](const TaskRange<u32>& ids) {
        const u32 lane = lane_of_thread();
        std::unique_lock<std::mutex> turn(shared_in_use, std::defer_lock);
        if (lane == shared)
            turn.lock();
        CMemoryWriter& stream = m_lanes[lane];
        NET_Packet packet;
        for (u32 id = ids.begin(); id != ids.end(); ++id)
        {
            CSE_ALifeDynamicObject* object = registry.object(ALife::_OBJECT_ID(id), true);
            if (!object)
                continue;
            const std::optional<bool> can_save = object->can_save_native();
            if (can_save == false)
                continue;

            Entry& entry = entries[id];
            entry.kept = can_save ? Kept::Yes : Kept::AskScript;
            entry.root = object->ID_Parent == NoParent && !object->redundant();
            entry.has_children = !object->children.empty();
            if (XmsSaves::Claims(registry, *object))
                continue;

            packet.r_pos = 0;
            if (!object->spawn_write_native(packet, TRUE))
                continue;
            entry.lane = lane;
            entry.offset = stream.tell();
            write_packet(stream, packet);
            write_update(stream, *object, packet);
            entry.size = u32(stream.tell() - entry.offset);
        }
    });

    // Every object that is nobody's, by its id, and after it what it holds.
    const auto kept = [&](ALife::_OBJECT_ID id) {
        Entry& entry = entries[id];
        if (entry.kept == Kept::AskScript)
        {
            const CSE_ALifeDynamicObject* object = registry.object(id, true);
            entry.kept = object && object->can_save() ? Kept::Yes : Kept::No;
        }
        return entry.kept == Kept::Yes;
    };
    xr_vector<ALife::_OBJECT_ID> order, branch;
    order.reserve(registry.objects().size() + 1);
    for (u32 root = 0; root < AllIds; ++root)
    {
        if (!entries[root].root || !kept(ALife::_OBJECT_ID(root)))
            continue;
        branch.push_back(ALife::_OBJECT_ID(root));
        while (!branch.empty())
        {
            const ALife::_OBJECT_ID id = branch.back();
            branch.pop_back();
            Entry& entry = entries[id];
            if (std::exchange(entry.taken, true) || !kept(id))
                continue;
            order.push_back(id);
            const CSE_ALifeDynamicObject* object = entry.has_children ? registry.object(id, true) : nullptr;
            if (object)
                branch.insert(branch.end(), object->children.rbegin(), object->children.rend());
        }
    }

    const u32 lane = lane_of_thread();
    CMemoryWriter& stream = m_lanes[lane];
    NET_Packet packet;
    m_records.reserve(order.size() + 1);
    for (const ALife::_OBJECT_ID id : order)
    {
        const Entry& entry = entries[id];
        if (entry.size)
        {
            m_records.push_back({entry.offset, entry.size, entry.lane});
            continue;
        }
        // (Gone when a script released it while another object was written.)
        CSE_ALifeDynamicObject* object = registry.object(id, true);
        if (!object)
            continue;
        const size_t offset = stream.tell();
        if (!XmsSaves::CaptureObject(registry, *object, stream, packet))
        {
            packet.r_pos = 0;
            object->Spawn_Write(packet, TRUE);
            write_packet(stream, packet);
            write_update(stream, *object, packet);
        }
        m_records.push_back({offset, u32(stream.tell() - offset), lane});
        ++m_scripted;
    }

    const size_t offset = stream.tell();
    if (XmsSaves::FinishCapture(registry, order, stream, packet))
        m_records.push_back({offset, u32(stream.tell() - offset), lane});
}

size_t ALifeObjectSnapshot::size() const
{
    size_t bytes = 3 * sizeof(u32); // the chunk's head and the count
    for (const Record& record : m_records)
        bytes += record.size;
    return bytes;
}

void ALifeObjectSnapshot::write(IWriter& stream) const
{
    stream.open_chunk(OBJECT_CHUNK_DATA);
    stream.w_u32(count());
    for (const Record& record : m_records)
        stream.w(m_lanes[record.lane].pointer() + record.offset, record.size);
    stream.close_chunk();
}
