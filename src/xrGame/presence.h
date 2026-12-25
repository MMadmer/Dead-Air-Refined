// Copyright (c) 2026 Grizzly
// Released under the MIT licence, see License.txt

#pragma once

#include "xrEngine/Feel_Touch.h"

namespace env
{
struct WindFrame;
}

// A body in the world: the player on his feet, a creature, a vehicle that moves. Whoever has one tells of it once a frame, in
// its update. One pass of Camera finds how it moved and where its feet are and shows it to everything that answers to a body -
// the grass, the wind, the water, the ice, the snow -, the same way for all of them.
struct Presence
{
    enum class Kind : u8
    {
        Player,
        Creature,
        Vehicle
    };

    struct Foot
    {
        Fvector place{}; // of its bone
        Fvector was{}; // in the frame before
        float sole{}; // how high the bone is over the sole
        float speed{}; // over the ground
        Fvector2 way{}; // the velocity over the ground, smoothed
    };
    static constexpr u32 feet_max = 4;

    // What is told.
    u16 object{u16(-1)};
    Kind kind{Kind::Creature};
    Fvector place{}; // on the ground under it
    float mass{};
    float breadth{}; // of the grass it lays, metres
    float press{}; // and how flat it lays it

    // What the pass finds. Seconds since it was told of before; none when that was long ago or somewhere else.
    float elapsed{};
    bool treads{}; // it touches the ground: no illusion, nothing that flies or climbs
    Fvector was{};
    Fvector velocity{};
    Fvector2 way{}; // over the ground, smoothed
    float water{}; // metres of it over the feet
    float surface{}; // its height there
    float splash{}; // the speed it was broken with in this frame
    u32 feet_count{};
    Foot feet[feet_max]{};

    [[nodiscard]] bool fresh() const { return elapsed <= 0.f; }
    [[nodiscard]] float speed() const { return _sqrt(velocity.x * velocity.x + velocity.z * velocity.z); }
};

namespace presence
{
void tell(const Presence& body);
void answer();
// The bodies go with the objects of their game.
void forget();

// Of a move in so many seconds: how fast it was, and none when nothing on foot goes so far - it was put there.
Fvector velocity_of(const Fvector& from, const Fvector& to, float seconds, float fastest);
// The force of moving air on a body that stands or falls, in newtons. A breeze is none.
Fvector drag(const Fvector& wind);
// Whether the air may push a body at this place at all, told without looking at what shelters it. Not only in a wind: a
// blast, a rotor or an anomaly moves the air in a calm as well.
bool may_push(const env::WindFrame& wind, const Fvector& place);
} // namespace presence
