// Copyright (c) 2026 Grizzly
// Released under the MIT licence, see License.txt

#pragma once

#include "debris_body.h"

#include <functional>

// What a broken thing falls into, as far as it is only seen and heard: boards of a crate, shards of a pane. Not objects of
// the level: they have no number, no script and no place in a save, cost two or three short rays a step until they rest,
// let everybody through and are pushed aside by who walks into them. How many may lie about is the quality preset's
// (ps_debris_max): past it a piece fades away, the farthest resting one first, and so does one whose time is up.
namespace debris
{
struct Broken
{
    shared_str model;
    Fmatrix place;
    float lifetime{};     // seconds, 0 for as long as there is room
    float mass_scale{1.f}; // of what the model says
};

// Every bone with a shape is a body of its own; the caller gives it its motion.
using Motion = std::function<void(Body& body, u16 bone, u32 bodies)>;

// Whether a part of a broken thing may be debris: a single bone with a shape, no user data, which is written for an
// object, and light enough for a man to push aside. The first question loads the model for the moment it is needed.
bool takes_part(const shared_str& model);
void fall_apart(const Broken& broken, const Motion& motion);
// The impulse is the one a man takes at the centre.
void blast(const Fvector& centre, float radius, float impulse);
// The ground in the box is another one now: what rested on it falls.
void ground_changed(const Fbox& box);

void update();
void level_unload();
} // namespace debris
