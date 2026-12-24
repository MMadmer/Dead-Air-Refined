// Copyright (c) 2026 Grizzly
// Released under the MIT licence, see License.txt
//
// A discharge of lightning as one record, rolled whole as it begins from the dice of its storm: where it is, how its light
// lives, the channel to look at and the thunder that follows. Whoever draws it, lights with it or sounds it reads the
// record; the same dice in the same storm give the same discharge.
#pragma once

#include "xrCore/_random.h"
#include "xrCore/_vector2.h"
#include "xrCore/_vector3d.h"

#include <array>

class CLAItem;

namespace env
{
// What the weather and the place say of the next discharge.
struct Storm
{
    Fvector3 eye{};
    float far_plane{400.f};
    float heading{}; // of the storm's cell, radians
    Fvector2 altitude{}; // the limits of how high over the horizon a channel begins, radians
    float near_share{0.94f}; // how far a channel is, in shares of the far plane
    float far_share{0.95f};
    float tilt{}; // how much a channel leans at the most, radians
    float duration{0.35f};
    float cloud_base{1500.f}; // of the clouds' deck, metres of the world
    float cloud_thickness{600.f};
};

struct Discharge
{
    // A return stroke, or a pulse of a discharge that stays in the cloud: when in the life, how long it glows, how bright.
    struct Stroke
    {
        float at{};
        float width{};
        float weight{};
    };
    struct Vertex
    {
        Fvector3 pos{};
        float way{}; // of the way from the cloud to the ground, 0..1
        float width{}; // shares of the trunk's
        float light{};
    };
    // A piece of the channel as it is heard.
    struct Rumble
    {
        Fvector3 pos{};
        float distance{};
        float delay{}; // seconds behind the crack
        float volume{};
        float frequency{};
    };

    static constexpr u32 max_strokes = 5;
    static constexpr u32 trunk_vertices = 65, branch_vertices = 17, max_branches = 5;

    bool hidden{}; // it stays in the cloud: a glow without a channel to look at
    bool grounded{}; // it strikes the ground at `ground`
    float life{}; // seconds
    Fvector3 direction{0.f, 1.f, 0.f}; // from the eye to where it leaves the cloud
    std::array<Fvector3, 3> deck{}; // the bent line of the channel in the cloud: its start, its bend and its end
    Fvector3 ground{};

    std::array<Stroke, max_strokes> strokes{};
    u32 stroke_count{};
    // Of a channel's strokes: what makes their mean one under the authored curve, and their part in the light.
    float stroke_scale{1.f};
    float stroke_part{};

    // The channel under the cloud: the trunk, then the branches, every one a line of vertices.
    std::array<Vertex, trunk_vertices + branch_vertices * max_branches> channel{};
    u32 branch_count{};

    std::array<Rumble, 3> thunder{};
    u32 thunder_count{};

    // How bright it is at a share of its life, by the authored colour of that moment.
    float Light(float share) const;
    // How far down the channel has come, 0..1: the leader reaches the ground with the first stroke.
    float Reach(float share) const;
};

// Whether there is ground within `range` metres of a ray, and how far.
using GroundRay = bool (*)(const Fvector3& from, const Fvector3& dir, float& range);

// `curve` is the authored colour of a channel's life: the strokes come where it is bright, and the light of the whole life
// is the curve's own.
Discharge RollDischarge(RandomStream& dice, const Storm& storm, const CLAItem& curve, GroundRay ground);
} // namespace env
