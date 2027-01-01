// Copyright (c) 2026 Grizzly
// Released under the MIT licence, see License.txt

#pragma once

#include "base/save_bytes.h"
#include "alife/save_extension_gameplay.h"

#include <array>
#include "base/save_extension_container.h"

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
inline constexpr Component Torn{4, 1};
inline constexpr Component Lessons{5, 1};
inline constexpr Component NamedBoosters{6, 1};
inline constexpr Component QuickSlots{7, 1};
inline constexpr Component Scope{8, 1};
inline constexpr Component Uses{9, 1};
inline constexpr Component FireMode{10, 1};
inline constexpr Component SecondMagazine{11, 1};

inline constexpr std::array registered{
    Vehicle, ShownBones, Seats, Torn, Lessons, NamedBoosters, QuickSlots, Scope, Uses, FireMode, SecondMagazine};

using SaveBytes::Reader;
using SaveBytes::Writer;

// The state of one component of a spawned object: a base or a member of what holds it.
class State
{
    u32 m_key{};

    friend void attach(const Component& component, u16 object, pcstr section, State& state);
    friend void detach(State& state);

protected:
    ~State();

public:
    // One that writes nothing has nothing to keep, and the save has no record of it.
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
