// Copyright (c) 2026 Grizzly
// Released under the MIT licence, see License.txt
#pragma once

#include <memory>

class CALifeObjectRegistry;

// The objects of the world as they stand at one moment, each as the bytes a save holds of it.
//
// An object whose writing ends in its own C++ class is written by whichever thread is free, all of them at once while
// the virtual machine rests. What a script writes of its objects, and what is a module's (XmsSaves), follows on the game
// thread in the order of the save: the bytes are those of one thread writing the objects one after another.
class ALifeObjectSnapshot
{
    struct Record
    {
        size_t offset;
        u32 size;
        u32 lane;
    };

    std::unique_ptr<CMemoryWriter[]> m_lanes; // one for each thread
    xr_vector<Record> m_records;              // in the order of the save
    u32 m_scripted{};

public:
    // Takes the objects, on the game thread.
    explicit ALifeObjectSnapshot(const CALifeObjectRegistry& registry);

    // Writes the save's chunk of objects, on any thread.
    void write(IWriter& stream) const;

    [[nodiscard]] u32 count() const { return u32(m_records.size()); }
    // The bytes write() writes.
    [[nodiscard]] size_t size() const;
    // How many of them the scripts and the modules had to be asked for.
    [[nodiscard]] u32 scripted() const { return m_scripted; }
};
