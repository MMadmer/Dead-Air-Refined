// Copyright (c) 2026 Grizzly
// Released under the MIT licence, see License.txt
//
// What leaves its prints in ground without snow (docs/dead-air/SNOW.md, "Prints in soft ground"): feet as they are set
// down, what moves by physics - wheels, a barrel that rolls, a body that is dragged -, the dead where they come to lie,
// blasts. The game's material under each says how the ground gives; where snow or water lies there is nothing to press.
#pragma once

struct Presence;
class CPhysicsShellHolder;

namespace soft_ground
{
// A living body in the world, once a frame.
void walk(const Presence& body, CPhysicsShellHolder& object);
void forget(u16 object);
// What has come to rest.
void lie(CPhysicsShellHolder& object);
void blast(const Fvector& place, float radius);
// Once a frame, after the bodies: the physics in motion.
void frame();
// Another game: nothing is remembered.
void reset();
} // namespace soft_ground
