// Copyright (c) 2026 Grizzly
// Released under the MIT licence, see License.txt
#pragma once

#include "xrCommon/xr_unordered_map.h"

#include <span>
#include <string_view>

class CSE_Abstract;

// Server entities made again from their records - the objects of a save, the spawn points of a spawn file - on the game
// thread.
//
// What the game makes of a section is found out once for all the records of it. The entities are made first, one after
// another, because a class of the scripts runs its constructor. The records that nothing but a C++ class reads are read
// by all the threads at once, while the virtual machine rests. The others are read as they are taken: a script finds in
// the world what the caller has put there of the records before its own, whole, and nothing of those after it.
class ServerEntityLoading
{
public:
    // How much of a record is the entity's class's: a packet the class reads past the end of was written by another one.
    enum class Fit : u8
    {
        Whole,
        Spawn,   // the update is another class's, or none
        Nothing, // the spawn data is
    };

private:
    struct Kind
    {
        shared_str section;
        CLASS_ID class_id{};
        bool known{};
    };

    struct Record
    {
        std::span<const u8> spawn, update;
        CSE_Abstract* entity{};
        u32 kind{};
        bool native{};
        Fit fit{};
    };

    xr_unordered_map<std::string_view, u32> m_kind_of;
    xr_vector<Kind> m_kinds;
    xr_vector<Record> m_records;
    NET_Packet m_packet;
    float m_made_ms{}, m_read_ms{};
    u32 m_read_in_turn{};

    static CSE_Abstract* make(const Kind& kind);
    static Fit read(const Record& record, NET_Packet& packet);

public:
    // One more record: a spawn packet and an update packet, each behind its length. The bytes stay where they are until
    // every entity is taken.
    void add(IReader& spawn, IReader& update);
    // Makes the entities and reads what the C++ classes read. Once, after the last record.
    void run();

    [[nodiscard]] u32 count() const { return u32(m_records.size()); }
    [[nodiscard]] const shared_str& section(u32 index) const { return m_kinds[m_records[index].kind].section; }
    // The entity of a record, null when the game does not know its section or the record is none: its section is the empty
    // one then. Once each, from the first to the last.
    [[nodiscard]] CSE_Abstract* take(u32 index);
    [[nodiscard]] Fit fit(u32 index) const { return m_records[index].fit; } // of a taken one
    // Another entity of the record, with its spawn data alone.
    [[nodiscard]] CSE_Abstract* make_from_spawn_data(u32 index);

    [[nodiscard]] float made_ms() const { return m_made_ms; }
    [[nodiscard]] float read_ms() const { return m_read_ms; } // by all the threads
    // How many of them are read as they are taken.
    [[nodiscard]] u32 read_in_turn() const { return m_read_in_turn; }
};
