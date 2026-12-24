// Copyright (c) 2026 Grizzly
// Released under the MIT licence, see License.txt

#pragma once

// The ice of the water for gameplay (docs/dead-air/WEATHER.md, ice): where the season's ice carries a man, what has
// broken it, and the material the physics, the bullets and the steps see there. The cover is env::WaterMap::IceAt's
// (the picture's rule), the thickness and its strength the climate's (da_climate_ice_strength). The level's AI graph
// never changes: the creatures that walk the graph keep off the water as they always did.

// What the ice of a point does under a weight.
enum EDaIce : u8
{
    da_ice_none = 0, // open water, or no ice at all
    da_ice_thin,     // ice too thin to carry anything: whatever steps on it goes through
    da_ice_weak,     // carries a man for a moment, cracking, then gives way
    da_ice_solid     // carries him
};

struct SDaIceCfg
{
    shared_str material{"materials\\ice"};
    float safe = 0.07f;       // m of sound ice that carries a man (DSNS: 7 cm of clear ice for one person)
    float hold = 0.03f;       // m under which it carries nothing
    float crack_min = 0.25f;  // s a man stands on ice just over `hold` before it gives way ...
    float crack_max = 4.f;    // ... and on ice just under `safe`
    float hole_radius = 0.9f; // m of a hole a man breaks
    float trail_radius = 0.6f; // m of the channel a man wading through thin ice opens
    float bullet_radius = 0.06f;
    float refreeze_hours = 8.f; // game hours a hole needs to skin over again in frost
    shared_str snd_crack, snd_break, snd_bullet_thin;
    shared_str ps_break, ps_splash, ps_bullet_thin;
};
const SDaIceCfg& da_ice_cfg();

// The ice's own material index (GAMEMTL_NONE_IDX when the library has none).
u16 da_ice_material();

// The state of the ice at a point of a water surface (p on or near the surface), and its strength (m of sound ice).
EDaIce da_ice_at(const Fvector& p, float* strength = nullptr);
// Whether a liquid triangle carries a weight at p: solid or weak ice, not broken. The physics' rule.
bool da_ice_holds(const Fvector& p);
// Whether the frost has made ice that carries a weight on still water at all: without it no point need be asked about.
bool da_ice_season();

// A hole broken into the ice (by a man, a blast, a bullet): kind 0 a hole of open water, 1 a bullet's star (the ice
// stays, cracked); it refreezes after a while in frost.
struct SDaIceHole
{
    Fvector2 xz{};
    float radius = 0.f;
    float surface = 0.f; // world y of the water surface there
    double born = 0.0;   // game day it was made
    u32 seed = 0;
    u8 kind = 0;
};
void da_ice_hole_add(const Fvector& p, float radius, u8 kind);
bool da_ice_in_hole(const Fvector& p);
const xr_vector<SDaIceHole>& da_ice_holes();
// The holes for the shaders, nearest the camera first: x, z, radius, kind * 1000 + seed % 1000. Every hole the ice keeps
// (da_ice_holes_max): with fewer, a trail of a few dozen lost its far end and took it back as the camera moved.
constexpr u32 da_ice_holes_max = 96;
constexpr u32 da_ice_holes_gpu = da_ice_holes_max;
u32 da_ice_holes_near(const Fvector& eye, Fvector4 (&out)[da_ice_holes_gpu]);
// The holes belong to the game they were broken in: they go with its objects (CLevel::remove_objects).
void da_ice_reset();
// xrEngine only: the refreeze of the frame (Frame/FrameSystems.cpp).
void da_ice_frame();
