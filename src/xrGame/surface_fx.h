// Copyright (c) 2026 Grizzly
// Released under the MIT licence, see License.txt

#pragma once

#include <mutex>
#include "xrEngine/Feel_Touch.h"

// Something has met a surface: a foot came down, a body fell. Whoever finds a contact hands it over, from any thread of
// the frame. One pass after the objects lets the creatures hear the steps and gives the contacts their sounds, dust,
// marks and rings on water by the pair of the two materials, the nearest first and each kind within its budget.
struct SurfaceContact
{
    enum class Kind : u8
    {
        Step,  // a creature's foot; the power is the step's own
        Body,  // a creature's body; the power is the speed into the surface by the root of the mass,
        Thing, // and so it is for anything else
        Count
    };

    Kind kind{};
    bool own{};           // the step of the player who looks from his own eyes
    u16 material{};       // of what has met the surface
    u16 surface{};        // and of the surface: water under the season's ice is the ice (ph_ice.h)
    u16 object{u16(-1)};  // whose foot or body it is, or none
    int triangle{-1};     // of the level, for a mark, or none
    Fvector point{};
    Fvector normal{0.f, 1.f, 0.f}; // out of the surface
    float power{};
};

namespace surface_fx
{
// What a contact asks for before the budgets.
struct Answer
{
    bool sound{};
    bool own_voice{}; // the sound of the object itself, one at a time: what moves in water or through leaves
    bool dust{};
    bool once{}; // the dust is a splash: one at a place for a while
    bool mark{};
    bool ring{};

    bool any() const { return sound || own_voice || dust || mark || ring; }
};

struct Planned
{
    u16 contact;
    Answer answer;
    float distance2;
};

// Where water answers with rings: how far from the eye, and from what power of a thing. (dead_air_x64_water.ltx)
struct Rings
{
    float reach{};
    float thing{};
};

// The contacts of a frame as they come in, from any thread. When there are more than it has room for, the farthest are left
// out and counted. The steps have a room of their own: a creature that hears does not depend on how much falls that frame.
class Gathering
{
public:
    static constexpr u32 steps_max = 256, knocks_max = 1024, contacts_max = steps_max + knocks_max;

    void add(const SurfaceContact& contact, float distance2);
    struct Taken
    {
        u32 steps, contacts; // the steps come first
        u32 left_out;
    };
    // Gives everything away; `contacts` has room for contacts_max.
    Taken take(SurfaceContact* contacts);

private:
    struct Entry
    {
        SurfaceContact contact;
        float distance2;
    };
    template <u32 Room>
    struct Nearest
    {
        Entry entries[Room]; // a heap with the farthest on top
        u32 count{};
        u32 left_out{};

        void add(const Entry& entry);
        u32 take(SurfaceContact* contacts);
    };

    std::mutex m_lock;
    Nearest<steps_max> m_steps;
    Nearest<knocks_max> m_knocks;
};

// `flags` are those of the surface's material.
Answer answer(const SurfaceContact& contact, u32 flags, float distance2, const Rings& rings = {});
// What the contacts of a frame get, the nearest first. The contacts that get nothing are left out.
u32 plan(const SurfaceContact* contacts, u32 count, const Fvector& eye, u32 (*flags_of)(u16 material), Planned* planned,
    const Rings& rings = {});

// A step is always taken: creatures hear it at any distance. Of the others only what will get an answer is.
void submit(const SurfaceContact& contact);
void play();
// The contacts go with the objects of their game.
void forget();
} // namespace surface_fx
