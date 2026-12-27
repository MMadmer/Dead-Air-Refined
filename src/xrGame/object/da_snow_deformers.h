// Copyright (c) 2026 Grizzly
// Released under the MIT licence, see License.txt
//
// Every creature, corpse and settled object stamps the snow (docs/dead-air/SNOW.md): feet with a contact
// gate, body capsules, one-off stamps of objects coming to rest, explosion craters; xrEngine's
// da_snow_stamp_add() collects them for the renderer's trail maps and the grass push map.
#pragma once

struct Presence;
struct SnowProfile;
class CPhysicsShellHolder;
class IGameObject;

// What a creature is to the ground it goes over: what its own rows say, else its class.
const SnowProfile& da_snow_profile_of(CPhysicsShellHolder& creature);
// Null when it is not in motion by the physics on its own: carried, alive, asleep.
CPhysicsShellHolder* da_snow_in_motion(IGameObject* object);

// A living body in the world, once a frame (presence.h): its feet and its belly.
void da_snow_deform_body(const Presence& body, CPhysicsShellHolder& object);
// An explosion at `pos` with blast radius `radius`.
void da_snow_deform_crater(const Fvector& pos, float radius);
// A bullet (a pellet) striking the static world at `point`, flying along `dir`; `wallmark` its mark's size (m);
// false when it left no mark (not under the snow, out of the window, the frame's list full).
bool da_snow_deform_bullet(const Fvector& point, const Fvector& dir, float wallmark);

// A physics object that just came to rest - a corpse, loot, an artefact, a prop: its footprint once.
void da_snow_deform_settled(CPhysicsShellHolder& object);
// Once a frame, after the bodies: the physics in motion ploughs (a barrel rolling, a crate pushed,
// a body dragged or kicked), the campfires melt the snow round them, and objects lying at rest that enter the stamp
// window (or were there when the snow came) get their footprint.
void da_snow_deform_frame();
// The depth of the snow over a point of the static world, m: 0 where it is bare, thinner than 2 cm, under a roof, on an
// upper floor or in the air.
float da_snow_depth_over(const Fvector& point);
// QA (qa_snow_probe): what the snow's gates see at a point - the tops round it, its cover, the depths.
void da_snow_probe(const Fvector& p);
// What the level's dress presses into the snow alone - its fires, its trodden patches -, for a level nobody walks: a
// level drawn under the main menu.
void da_snow_deform_dress();
// A new level (the bake) or another game on the same one: every remembered object is forgotten.
void da_snow_deform_reset();
