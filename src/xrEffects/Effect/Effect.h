// Copyright (c) 2026 Grizzly
// Released under the MIT licence, see License.txt
//
// An effect ready to play: what its text became. It never changes, any number of instances play it at once.
#pragma once

#include "xrEffects/Language/Syntax.h"
#include "xrEffects/Program/Grid.h"
#include "xrEffects/Program/Program.h"
#include "xrEffects/Program/Value.h"

#include <map>
#include <memory>
#include <optional>
#include <string>
#include <vector>

namespace effects
{
constexpr u32 no_slot = ~0u;

// A property that is read once, when the effect is loaded.
struct Setting
{
    std::string text; // of a text or a symbol
    std::array<float, 4> number{};
    u8 width = 0;     // numbers there are
};

class Settings
{
    std::map<std::string, Setting, std::less<>> m_all;

public:
    void set(std::string name, Setting value) { m_all.insert_or_assign(std::move(name), std::move(value)); }
    const Setting* find(std::string_view name) const;
    float number(std::string_view name, float otherwise) const;
    // One that is given for each quality in brackets, the lowest first: distance = (30, 60, 90).
    float number_at(std::string_view name, float otherwise, u32 quality) const;
    bool truth(std::string_view name, bool otherwise) const;
    std::string_view text(std::string_view name, std::string_view otherwise = {}) const;
};

// A number of an instance: in a slot of it, or the same for all of them.
struct Kept
{
    u32 slot = no_slot;
    u32 bits = 0;
};

// What an emitter's update leaves for the particles that are to be born.
struct Spawner
{
    Kept count; // whole
    Kept first; // seconds from the beginning of the tick to the first birth
    Kept every; // and between two of them
    Kept group; // whole
};

// What particles tell, and what is in it.
struct Event
{
    std::string name;
    Layout record;
    bool of_world = false; // a channel of the whole world and not the effect's own
};

// Particles that are born of the events of an emitter, of this effect or of the whole world.
struct Handler
{
    u32 emitter = no_slot; // whose events; none for a channel's
    std::string event;
    Layout record; // what it is told, of a channel
    Layout born;
    u32 least = 1, most = 1; // born of each
    float chance = 1;
    Program spawn;
    std::vector<std::pair<u32, u32>> taken; // a slot of the event's record and the slot it is put into
};

// A pass over all living particles after they have been updated.
struct Stage
{
    // For whom else it runs, besides the particle itself.
    enum class Meets : u8
    {
        Nobody,
        Near,   // every other one that is near
        Linked, // those whose numbers it keeps
    };
    // What is told of another particle: the slot it is kept in and the slot it is put into, of the instance for those that
    // are near and behind the particle's own for those that are linked.
    struct Told
    {
        u32 from, to, width;
    };

    std::string name;
    u32 repeats = 1;
    u32 levels = ~0u;      // of a crowd, those before this one take part
    Meets meets = Meets::Nobody;
    u32 of = no_slot;      // the emitter the others are of
    float within = 0;      // metres those that are near may be away, 0 for all of them
    std::vector<Kept> links; // whole: the numbers of those that are linked
    u32 met = no_slot;     // a slot behind the particle's own: whether there is one with such a number
    std::vector<Told> others;
    bool in_place = false; // of a grid: what has changed is seen by the other cells at once
    bool once = false;     // of a grid: only in its first tick
    std::vector<u32> turned; // of a grid: the slots it reads of other cells and changes, as places in Grid::doubled
    Program program;
};

enum class Shown : u8
{
    Sprites,
    Ribbon,
    Mesh,
    Light,
    Decal,
    // Of the cells of a grid: what fills its box, and a cloth laid over a flat one.
    Volume,
    Sheet,
};
// Each cell has a record at its own place, whether it is seen or not.
constexpr bool is_of_cells(const Shown shown) { return shown == Shown::Volume || shown == Shown::Sheet; }

// How far from its place a particle is seen: `factor` of the longest of these.
struct Reach
{
    std::array<Kept, 3> parts;
    u32 width;
    float factor;
};

struct Renderer
{
    Shown shown;
    Settings settings;
    Layout record;   // what is drawn of a particle
    Program program; // makes it out of the particle, every frame
};

namespace card
{
struct Kernels;
}

// Pages that are far from the camera go on less often. Who is in one lies near the others of it.
struct Levels
{
    static constexpr u32 most_levels = 4;

    u32 count = 1;
    std::array<float, most_levels> ends{};    // metres from the camera; the last has none
    std::array<u32, most_levels> every{1, 1, 1, 1}; // frames for a tick
    std::array<u32, most_levels> most{};      // particles there may be at each, the nearest first; 0 for any
};

struct Emitter
{
    std::string name;
    Target target = Target::Processor;
    std::optional<Grid> grid; // its particles are the cells of one: all are born at once and none dies
    bool local = false; // its particles move with the effect
    u32 most = 1000;    // living at once
    Settings settings;

    Layout particle; // what is kept of one
    Layout born;     // what is told of one that is born, behind the particle's own slots
    Program spawn;
    Program update;
    std::vector<Stage> stages;
    std::vector<Handler> handlers;
    std::vector<Event> events;
    std::vector<Renderer> renderers;
    std::vector<Spawner> spawners;
    std::shared_ptr<const card::Kernels> card; // what the video card runs, of one that lives there
    Kept state;         // whole: 0 while it goes on, 1 when nothing more is born
    bool ends = false;  // by itself
    std::array<Kept, 3> place;  // of a particle
    bool has_place = false; // without one its particles are where the effect is
    std::array<Kept, 3> velocity;
    // What the player writes and not the emitter's own programs, slots of a particle.
    struct Told
    {
        u32 id = no_slot, behind = no_slot, level = no_slot, signals = no_slot, signal_place = no_slot, signal_power = no_slot;
    } told;
    Levels levels;
    std::vector<std::string> signals; // what its particles may be called, a bit each
    std::vector<Reach> reach;   // the farthest counts
};

struct User
{
    std::string name;
    Type type;
    std::array<float, 4> value{}; // the default, the bits of a whole one
    u32 slot = no_slot;           // none when nothing reads it
};

struct Effect : std::enable_shared_from_this<Effect>
{
    std::string name;
    Settings settings;
    std::string kind;
    Settings kind_settings; // what it has in common with the others of its kind
    std::vector<User> users;
    std::vector<Emitter> emitters;

    Layout instance; // what is kept of one
    Program start;
    Program update;
    struct Told
    {
        u32 what; // of the names every effect knows: standard_names()
        u32 slot;
        u32 emitter; // of what is told of an emitter
    };
    std::vector<Told> told; // written before each tick
    std::vector<std::pair<u32, u32>> before; // a slot and the slot its value of the last tick goes to
    Kept state; // whole, as an emitter's
    u32 warm = no_slot;    // which of `users` tells how long it has been there already, in place of the setting
    bool ends = false; // by itself

    struct Child
    {
        std::string name;
        std::vector<std::string> gives; // the names of its own numbers that are given to it, without "user."
        bool operator==(const Child&) const = default;
    };
    std::vector<Child> children;     // effects its particles play
    std::vector<std::string> sounds; // and sounds
    bool asks_body = false; // its particles hold to what it is on
    bool has_grids = false; // no particle goes through a stage before all have been born
    u32 turn = no_slot;     // whole, a number of the instance: how many times the stage that runs has run in this tick
    u32 body_points = 0;    // of its surface, for those that live on the video card
};
} // namespace effects
