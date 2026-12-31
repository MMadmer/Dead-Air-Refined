// Copyright (c) 2026 Grizzly
// Released under the MIT licence, see License.txt
//
// The store of cooked data (docs/dead-air/ASSETS.md, "Cooked data"): what the engine derives from the game's data and takes
// long to make. A piece is a file beside the user's data, named by its kind and by the hash of everything it was made of:
// one that is found is the right one, one that is missing, cut off or spoilt is made again.
#pragma once

#include "xrCore/Platform/File.h"
#include "xrCore/xr_types.h"

#include <memory>
#include <mutex>
#include <span>
#include <string>
#include <type_traits>
#include <unordered_map>
#include <unordered_set>

namespace Assets
{
// What a piece is made of: the bytes of its sources, the settings, and the version of the code that makes it.
class Recipe
{
public:
    // The kind is a part of the file's name: Latin letters. The version rises with every change of the piece's parts and of
    // the code they come from.
    Recipe(pcstr kind, u32 version);

    void add_bytes(const void* data, size_t size);
    template <typename T>
        requires(std::is_arithmetic_v<T> || std::is_enum_v<T>)
    void add(const T value)
    {
        add_bytes(&value, sizeof(value));
    }
    // A file of the game by what is in it, whatever its name. An archive knows that of its files, and they are not read for
    // it. False when there is none, which is a part of the recipe like any other.
    bool add_file(pcstr path);

    [[nodiscard]] pcstr kind() const { return m_kind; }
    [[nodiscard]] u64 key() const { return m_key; }

private:
    pcstr m_kind;
    u64 m_key;
};

// A piece out of the store, in memory of its own: its parts as they were given.
class Cooked
{
public:
    [[nodiscard]] explicit operator bool() const { return m_count != 0; }
    [[nodiscard]] size_t parts() const { return m_count; }
    // At a multiple of 64 bytes. Empty past the last.
    [[nodiscard]] Platform::Bytes part(size_t index) const;
    // As values; empty when the part is no whole number of them.
    template <typename T>
        requires std::is_trivially_copyable_v<T>
    [[nodiscard]] std::span<const T> all(size_t index) const
    {
        static_assert(alignof(T) <= sizeof(Line));
        const Platform::Bytes bytes = part(index);
        if (bytes.size() % sizeof(T))
            return {};
        return {reinterpret_cast<const T*>(bytes.data()), bytes.size() / sizeof(T)};
    }
    // The one value the part is, or null.
    template <typename T>
    [[nodiscard]] const T* one(size_t index) const
    {
        const std::span<const T> values = all<T>(index);
        return values.size() == 1 ? values.data() : nullptr;
    }

private:
    friend class CookedStore;
    struct alignas(64) Line
    {
        u8 bytes[64];
    };

    std::unique_ptr<Line[]> m_lines;
    size_t m_count{};
};

// Every method is any thread's, and all but `figures` go to the disk: they are a loader's or a job's, not the frame's.
class CookedStore
{
public:
    static constexpr size_t MOST_PARTS = 32;

    // Of a folder, which comes to be with the first piece. All pieces together weigh `room` at most, and less where the disk
    // is nearly full: those that nobody asked for the longest go. What this run has used stays, and once that fills the room
    // nothing more is kept.
    CookedStore(std::string folder, u64 room);

    [[nodiscard]] Cooked find(const Recipe& recipe);
    // One that could not be written is made again by the next run. One that the store holds from another run gives way: it is
    // made again because what asked for it refused it.
    void keep(const Recipe& recipe, std::span<const Platform::Bytes> parts);

    struct Figures
    {
        size_t pieces;
        u64 bytes;
        u64 room;
        // Of this run.
        u32 found;
        u32 made;
        u32 spoilt;
        u32 removed;
    };
    [[nodiscard]] Figures figures();

private:
    struct Piece
    {
        u64 size;
        s64 used; // seconds since 1970, the time of the file
        u64 turn; // of the last use in this run, 0 for none
        bool made; // by this run
    };
    using Pieces = std::unordered_map<std::string, Piece>;

    // Under the lock.
    void read_folder();
    void use(Piece& piece);
    void forget(Pieces::iterator piece);
    void make_room();

    [[nodiscard]] std::string path_of(const std::string& name) const { return m_folder + name; }
    [[nodiscard]] static Cooked read(pcstr path, u64 key);

    const std::string m_folder;
    u64 m_room;

    std::mutex m_lock;
    Pieces m_pieces;
    std::unordered_set<std::string> m_being_written;
    u64 m_bytes{};
    u64 m_in_use{}; // the bytes of what this run has used or is writing
    u64 m_turn{};
    bool m_known{};
    // The disk refuses: nothing more is written in this run.
    bool m_refused{};
    u32 m_found{};
    u32 m_made{};
    u32 m_spoilt{};
    u32 m_removed{};
};

// The store of the program: $app_data_root$\cache\cooked.
CookedStore& cooked();
} // namespace Assets
