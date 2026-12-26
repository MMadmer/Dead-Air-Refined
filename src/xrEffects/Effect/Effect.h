// Copyright (c) 2026 Grizzly
// Released under the MIT licence, see License.txt
//
// An effect ready to play: what its text became. It never changes, any number of instances play it at once.
#pragma once

#include "xrEffects/Language/Syntax.h"
#include "xrEffects/Program/Program.h"
#include "xrEffects/Program/Value.h"

#include <map>
#include <memory>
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
    // What is told of another particle: the slot it is kept in and the slot of the instance it is put into.
    struct Told
    {
        u32 from, to, width;
    };

    std::string name;
    u32 repeats = 1;
    bool of_pairs = false; // it runs for every other particle that is near
    float within = 0;      // metres, 0 for all of them
    std::vector<Told> others;
    Program program;
};

enum class Shown : u8
{
    Sprites,
    Ribbon,
    Mesh,
    Light,
    Decal,
    Volume,
};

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

struct Emitter
{
    std::string name;
    Target target = Target::Processor;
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
    bool ends = false; // by itself

    std::vector<std::string> children; // effects its particles play
    std::vector<std::string> files; // it was made of, to be read again when one changes
};
} // namespace effects
