// Copyright (c) 2026 Grizzly
// Released under the MIT licence, see License.txt

#pragma once

#include "save_extension_gameplay.h"

#include <array>
#include <bit>
#include <span>
#include <type_traits>

class CALifeObjectRegistry;

// What a spawned object keeps beside the base game's record of it. A part of an object names its component and gets a
// record of its own in the extension save, without a chunk, an index and a binding by hand
// (docs/dead-air/SAVE_COMPATIBILITY.md, "Components").
namespace SaveComponents
{
struct Component
{
    u16 id; // the low word of the chunk's type; an id is never given to another component
    u16 version;
};

inline constexpr Component Vehicle{1, 1};
inline constexpr Component ShownBones{2, 1};
inline constexpr Component Seats{3, 1};

inline constexpr std::array registered{Vehicle, ShownBones, Seats};

class Writer
{
    xr_vector<u8>& m_bytes;

public:
    explicit Writer(xr_vector<u8>& bytes) : m_bytes(bytes) {}

    template <typename T>
    void write(T value)
    {
        static_assert(std::is_arithmetic_v<T> && !std::is_same_v<T, bool> && std::endian::native == std::endian::little);
        const auto bytes = std::bit_cast<std::array<u8, sizeof(T)>>(value);
        m_bytes.insert(m_bytes.end(), bytes.begin(), bytes.end());
    }
    void write(std::span<const u8> bytes) { m_bytes.insert(m_bytes.end(), bytes.begin(), bytes.end()); }
};

// Reads inside its bytes alone: past their end every value is zero and good() is false from then on.
class Reader
{
    std::span<const u8> m_left;
    bool m_good{true};

public:
    explicit Reader(std::span<const u8> bytes) : m_left(bytes) {}

    [[nodiscard]] bool good() const { return m_good; }
    [[nodiscard]] bool finished() const { return m_left.empty(); }

    std::span<const u8> bytes(size_t size)
    {
        if (!m_good || size > m_left.size())
        {
            m_good = false;
            return {};
        }
        const std::span<const u8> result = m_left.first(size);
        m_left = m_left.subspan(size);
        return result;
    }

    template <typename T>
    T read()
    {
        static_assert(std::is_arithmetic_v<T> && !std::is_same_v<T, bool> && std::endian::native == std::endian::little);
        const std::span<const u8> source = bytes(sizeof(T));
        std::array<u8, sizeof(T)> value{};
        std::copy(source.begin(), source.end(), value.begin());
        return std::bit_cast<T>(value);
    }
};

// The state of one component of a spawned object: a base or a member of what holds it.
class State
{
    u32 m_key{};

    friend void attach(const Component& component, u16 object, pcstr section, State& state);
    friend void detach(State& state);

protected:
    ~State();

public:
    virtual void save_state(Writer& record) const = 0;
    // Takes the state over only when the whole record is good().
    virtual void load_state(Reader& record, u16 version) = 0;
};

// The object has spawned: its record, if there is one, is read, and from here on a save asks the state itself.
void attach(const Component& component, u16 object, pcstr section, State& state);
// The object leaves the level: its record keeps the state until it is back, unless the object is gone for good.
void detach(State& state);

// The records of the objects this world holds, each as its object is now.
void capture(const CALifeObjectRegistry& world, SaveExtensionGameplay::ChunkMutationList& mutations);
void stage(const SaveExtensionContainer::ChunkList& chunks);
void forget(u16 object);
void clear();
} // namespace SaveComponents
