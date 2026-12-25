// Copyright (c) 2026 Grizzly
// Released under the MIT licence, see License.txt
//
// The eyesight of everybody, once a frame beside the picture. Whoever has thought this frame asks for a look; then
//
//     look    many at once: what the view of each asking eye takes in
//     choose  one after another: what of it matters to the owner, and which bodies the rays need
//     pose    many at once: each of those bodies once, for all who look at it
//     rays    many at once: every eye sends its own, to points it draws from a sequence of its own
//
// Every ray that is asked for is cast in the frame that asked: how many think in a frame is what bounds them
// (docs/dead-air/NPC_AI.md, "Sight").
//
// What an eye finds depends on the eye, the bodies and the level, never on the threads or on who else looks. The owner
// takes it up in its next update.
#pragma once

#include "object/ai/perception/eye.h"
#include "creature/ai/perception/body_points.h"

#include "xrCDB/xrCDB.h"

#include <mutex>

class CStatTimer;
class IKinematics;
class SpatialIndex;

namespace Perception
{
// What an owner asks for: a look around and the rays to what it met, by turns, or both together.
enum class Glance : u8
{
    ByTurns,
    Whole
};

class Sight
{
public:
    // What the eyes look at, from whoever runs the pass.
    struct World
    {
        const CDB::MODEL& level;
        const SpatialIndex& things;
        float (*through)(u32 material); // the share of the light that gets through it
        CStatTimer& looks;
        CStatTimer& rays;
    };

    // From any thread. An eye that already waits keeps its place.
    void ask(Eye& eye, Glance glance = Glance::ByTurns);
    void cancel(Eye& eye);

    // `alone`: on this thread only.
    void run(const World& world, bool alone);

private:
    struct Asked
    {
        Eye* eye;
        Glance glance;
        bool looks;
        bool casts;
        const IGameObject* keeps_on; // between two looks the rays go to this one alone
        Fvector from;
    };

    // A body as it stands this frame.
    struct Body
    {
        IGameObject* object;
        u16 id;
        bool solid; // without a form nobody sees it
        IKinematics* bones; // null when it is looked at as a box
        u32 first_part, parts;
        Fmatrix world;
        Fmatrix box; // of the unit sphere in the box around the object
    };

    std::mutex m_lock;
    xr_vector<Asked> m_waiting;
    // of the thread that runs, kept for their storage
    xr_vector<Asked> m_running;
    xr_vector<Body> m_bodies;
    xr_vector<BodyPart> m_parts;

    static void look(const World& world, Asked& asked);
    void choose(Asked& asked);
    void take_form(Body& body);
    void cast(const World& world, const Asked& asked) const;
    void cast_at(const World& world, Eye& eye, Eye::Target& target, const Fvector& from, const Watcher::Rays& rays,
        RandomStream& random) const;
    [[nodiscard]] const Body& body_of(const Eye::Target& target) const;
    void aim(Eye::Target& target, const Body& body, RandomStream& random) const;
};

// The share of the light that gets through the level along the ray, `through` telling it of a material; 0 once it is
// less than the threshold, whatever is still ahead. The wall that stopped it is kept.
float through_level(const CDB::MODEL& level, const Fvector& from, const Fvector& dir, float range, const Watcher::Rays& rays,
    float (*through)(u32 material), Eye::Wall& wall);
} // namespace Perception
