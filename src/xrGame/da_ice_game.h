// Copyright (c) 2026 Grizzly
// Released under the MIT licence, see License.txt

#pragma once

#include "xrEngine/Feel_Touch.h"

// The ice under whoever walks or drives on it and under fire (docs/dead-air/WEATHER.md, ice). The engine says where the ice
// holds (xrEngine da_ice.h) and the physics stands on it; here a weight cracks the weak ice and breaks it, a body in the
// water breaks a channel through it, a bullet chips it or holes it, a blast breaks it - with their sounds and
// particles.

struct Presence;
class CPhysicsShellHolder;

// A body in the world and the ice under it, once a frame (presence.h); and one that is there no longer.
void da_ice_bear(const Presence& body, CPhysicsShellHolder& object);
void da_ice_forget(u16 object);

// The static world was hit at `p` on a liquid triangle: the bullet's material there (the ice's where it holds), and its
// mark when it struck. `solid` = the material the bullet stopped on is the ice.
u16 da_ice_bullet_material(u16 material, const Fvector& p);
void da_ice_bullet_hit(const Fvector& p, bool solid);

// A blast at the water's surface point `p` over ice: breaks it by the blast's radius and the ice's strength. True when
// the ice was there (the caller's open-water response stays off).
bool da_ice_blast(const Fvector& p, float blast_radius);

// QA console commands (console_commands.cpp): qa_ice_goto, qa_ice_probe, qa_ice_bullet.
void da_ice_register_console();
