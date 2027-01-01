// Copyright (c) 2026 Grizzly
// Released under the MIT licence, see License.txt
//
// What stands before a man that he may step onto, vault over or climb: how far and how high its edge is, how thick it is,
// what is behind it and whether his body has room there. A wall without an opening over it is none, and neither is a slope or
// a flight of stairs. Knows nothing of the level: who asks says what the boxes meet.
#pragma once

#include "Common/math/BoxSweep.h"
#include "Common/world/BodyFrame.h"
#include "player/PlayerMovement.h"
#include "xrCore/Tuning.h"

#include <array>
#include <optional>

// configs\engine\parkour.ltx
struct ObstacleSearchData
{
    float half_width;
    std::array<float, 3> heights; // by Stance
    float opening, opens_by, head;
    float level_top, steep_front, across_most, aslant;
    float same_top, walks_up, deepest;
    float pale, pale_falls;
    float stands_on, stands_in, foot, foot_steepest;

    // The level is gathered around the man as far as the boxes of these sizes go (CActor::LookForObstacle).
    void Read(const Tuning::Section& in)
    {
        in(half_width, "half_width", 0.05f, 0.25f);
        in(heights, "heights", 0.5f, 2.f);
        in(opening, "opening", 0.2f, 2.f);
        in(opens_by, "opens_by", 0.f, 1.f);
        in(head, "head", 0.5f, 2.f);
        in(level_top, "level_top");
        in(steep_front, "steep_front");
        in(across_most, "across_most");
        in(aslant, "aslant", 0.f);
        in(same_top, "same_top", 0.f, 0.4f);
        in(walks_up, "walks_up");
        in(deepest, "deepest", 0.f);
        in(pale, "pale");
        in(pale_falls, "pale_falls");
        in(stands_on, "stands_on");
        in(stands_in, "stands_in");
        in(foot, "foot");
        in(foot_steepest, "foot_steepest");
    }
};
inline const Tuning::Table<ObstacleSearchData> g_obstacle_search{"engine_parkour_search"};

struct ObstacleFace
{
    float share{1.f}; // of the way that is free
    Fvector normal{};
    bool bears{true}; // a man may lean on it
};

class ObstacleRoom
{
public:
    virtual ObstacleFace Look(const BoxSweep::Box& box, const Fvector& way) const = 0;
    virtual bool IsFree(const BoxSweep::Box& box) const = 0;

protected:
    ~ObstacleRoom() = default;
};

// Metres, from the feet of who stands before it.
struct Obstacle
{
    Fvector way{0.f, 0.f, 1.f}; // flat, over its edge
    float distance{}; // to the edge along the way
    float top{};
    float depth{}; // of the top along the way, as far as it was looked at
    bool ends{}; // the depth is the whole of it
    float headroom{}; // over the top
    std::optional<Stance> on_top; // the highest he may take there
    float holds{}; // how far over the edge he gets on his feet

    // Where he gets on his feet behind it, one place after another from its far edge on: as far as nothing bars the way, and
    // the ground is there and is walked on without a climb.
    struct Spot
    {
        float floor;
        Stance stance; // the highest he may take there
    };
    static constexpr float first_spot = 0.4f, next_spot = 0.2f; // metres behind the far edge
    static constexpr u32 most_spots = 9;
    static constexpr float last_spot = first_spot + next_spot * float(most_spots - 1);
    std::array<Spot, most_spots> behind;
    u32 spots{};

    // He ends so far behind it: the highest ground on the way there, and what he is there.
    std::optional<Spot> Behind(float way) const;
};

class ObstacleSearch
{
public:
    float reach{}; // metres before the feet
    float lowest{};
    float highest{};
    float drop{}; // the deepest ground behind it, under the feet
    float deepest{g_obstacle_search->deepest}; // how far its top is looked at
    float behind{Obstacle::last_spot}; // and the ground behind it
    // How far from straight on he may go over it, radians.
    float aslant{deg2rad(g_obstacle_search->aslant)};

    std::optional<Obstacle> Find(const BodyFrame& feet, const ObstacleRoom& room);
    // Something of a height he may step onto is right before him. Far cheaper than to look for it.
    bool IsMet(const BodyFrame& feet, const ObstacleRoom& room) const;
    // Nothing is where he would stand; what is lower than a step does not count.
    static bool HasRoom(const BodyFrame& feet, Stance stance, const ObstacleRoom& room);
    // What was missing the last time, for the log.
    pcstr miss{""};
};
