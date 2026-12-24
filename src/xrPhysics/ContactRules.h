// Copyright (c) 2026 Grizzly
// Released under the MIT licence, see License.txt

#pragma once

class IPhysicsShellHolder;

// How a body meets others, beside the classes it is of (CollideClasses.h) and the materials of the two. Set between the
// steps of the world and read inside of them by any thread.
struct SPHContactRules
{
    const void* whole{}; // the bodies of one whole pass through each other
    const IPhysicsShellHolder* owner{}; // whose the body is
    const IPhysicsShellHolder* passes{}; // whose bodies it passes through
    float grip{1.f}; // by the friction of the two materials
    bool alone{}; // passes all other bodies: the level is all it meets
    bool ghost{}; // holds nothing and is held by nothing, and meets things all the same
    bool others_stand{}; // whatever it meets is not pushed by it and stands like the level
    bool actor_obstacles{}; // is held by an obstacle for the actor, though its material lets bodies through
    bool all_obstacles{}; // is held by any material that lets bodies through
    bool door{}; // lets through whatever is somebody's and is not held by doors
    bool held_by_doors{};
    bool heard{}; // the game is told of its contacts
};

// Whether no contact of two bodies is even looked for.
constexpr bool pass_by(const SPHContactRules& one, const SPHContactRules& other)
{
    const auto lets_through = [](const SPHContactRules& a, const SPHContactRules& b) {
        return (a.passes && a.passes == b.owner) || (a.door && b.owner && !b.held_by_doors);
    };
    return one.alone || other.alone || (one.whole && one.whole == other.whole) || lets_through(one, other) ||
        lets_through(other, one);
}
