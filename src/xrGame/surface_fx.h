// Copyright (c) 2026 Grizzly
// Released under the MIT licence, see License.txt

#pragma once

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
};

struct Planned
{
    u16 contact;
    Answer answer;
    float distance2;
};

inline constexpr u32 contacts_max = 1024;

// `flags` are those of the surface's material.
Answer answer(const SurfaceContact& contact, u32 flags, float distance2);
// What the contacts of a frame get, the nearest first. The contacts that get nothing are left out.
u32 plan(const SurfaceContact* contacts, u32 count, const Fvector& eye, u32 (*flags_of)(u16 material), Planned* planned);

void submit(const SurfaceContact& contact);
void play();
void level_unload();
} // namespace surface_fx
