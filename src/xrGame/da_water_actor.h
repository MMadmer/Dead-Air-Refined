// Copyright (c) 2026 Grizzly
// Released under the MIT licence, see License.txt

#pragma once

// The actor in water (DESIGN2 section 4): wading, footstep wakes and splashes, the entry
// splash, the landing damage water takes and the dose an injurious liquid delivers. Data lives
// in dead_air_x64_water.ltx [water_actor] - mechanism in code, bindings in data - and the
// particle names are the game's own hit_fx set. Header-only, one lazily loaded copy shared by
// the movement control, the pass over the bodies in the world (presence.h) and the physics collision path.
//
// Everything here reads the level's baked water field, env::frame().water. A level without a field simply
// reports no depth, which degrades to the behaviour before this work rather than to nothing.

#include "xrCore/xr_ini.h"
#include "xrEngine/IGame_Persistent.h"
#include "xrEngine/Environment.h"
#include "ParticlesObject.h"
#include "xrEngine/da_ice.h"
#include "xrEngine/da_particle_suppress.h"
#include "xrEngine/env/EnvironmentFrame.h"
#include "xrEngine/env/Water.h"
#include "xrEngine/Feel_Touch.h"

struct SDaWaterActorCfg
{
    // ---- Wading. Depths are metres of water standing over the feet. ----
    float ankle{0.12f}; // the wade state, the step splash and the dose all start here
    float wade_full{1.30f}; // depth at which the slow-down bottoms out
    float wade_speed_min{0.40f}; // movement scale at wade_full and past it
    float sprint_depth{0.45f}; // no sprinting deeper than this
    float jump_depth{0.80f}; // no jumping deeper than this

    // ---- The pressure footprint of a moving leg (env::Water::Wake). ----
    float wake_radius{0.10f}; // metres, the leg's own: the sim digs its Bernoulli trough here
    float wake_strength{1.f}; // scale on that trough

    // ---- The discrete splash a footstep throws. ----
    float step_splash_depth{0.05f};
    shared_str ps_step{"hit_fx\\hit_water_00"};

    // ---- Breaking the surface: a jump into a pond, a body dropped into one. ----
    float entry_speed_min{2.5f};
    float entry_speed_max{11.f};
    float entry_radius_min{1.f};
    float entry_radius_max{3.2f};
    shared_str ps_entry{"hit_fx\\effects\\hit_water_splash_01"};
    shared_str ps_entry_big{"hit_fx\\effects\\hit_water_splash_02"};

    // ---- Landing damage through water (CPHMovementControl::UpdateCollisionDamage). ----
    float fall_water_shallow{0.9f}; // metres the legs reach the bottom through: no cushion
    float fall_water_stop_length{3.5f}; // metres of water past that per e-fold of landing speed
    float fall_water_surface_impact{0.7f}; // share of the entry speed the surface hits back with

    // ---- The dose from an injurious liquid: the binary tick becomes a depth and a motion. ----
    float rad_depth_ref{1.0f}; // depth at which the material's own rate is reached
    float rad_depth_floor{0.20f}; // share of that rate when barely in it
    float rad_move_bonus{0.50f}; // extra share at rad_move_speed - stirring it up costs more
    float rad_move_speed{3.0f};

    // ---- The visor's droplets after the eye comes back out. ----
    float drops_rise{2.5f}; // per second while the eye is under
    float drops_fall{0.25f}; // per second once it is out
};

inline const SDaWaterActorCfg& da_water_actor_cfg()
{
    static SDaWaterActorCfg cfg;
    static bool loaded = false;
    if (!loaded)
    {
        loaded = true;
        string_path path;
        FS.update_path(path, "$game_config$", "dead_air_x64_water.ltx");
        if (FS.exist(path))
        {
            CInifile ini(path, TRUE);
            if (ini.section_exist("water_actor"))
            {
                const auto rf = [&](pcstr line, float def) {
                    return ini.line_exist("water_actor", line) ? ini.r_float("water_actor", line) : def;
                };
                const auto rs = [&](pcstr line, const shared_str& def) {
                    return ini.line_exist("water_actor", line) ? ini.r_string("water_actor", line) : def;
                };
                cfg.ankle = rf("ankle", cfg.ankle);
                cfg.wade_full = rf("wade_full", cfg.wade_full);
                cfg.wade_speed_min = rf("wade_speed_min", cfg.wade_speed_min);
                cfg.sprint_depth = rf("sprint_depth", cfg.sprint_depth);
                cfg.jump_depth = rf("jump_depth", cfg.jump_depth);
                cfg.wake_radius = rf("wake_radius", cfg.wake_radius);
                cfg.wake_strength = rf("wake_strength", cfg.wake_strength);
                cfg.step_splash_depth = rf("step_splash_depth", cfg.step_splash_depth);
                cfg.ps_step = rs("ps_step", cfg.ps_step);
                cfg.entry_speed_min = rf("entry_speed_min", cfg.entry_speed_min);
                cfg.entry_speed_max = rf("entry_speed_max", cfg.entry_speed_max);
                cfg.entry_radius_min = rf("entry_radius_min", cfg.entry_radius_min);
                cfg.entry_radius_max = rf("entry_radius_max", cfg.entry_radius_max);
                cfg.ps_entry = rs("ps_entry", cfg.ps_entry);
                cfg.ps_entry_big = rs("ps_entry_big", cfg.ps_entry_big);
                cfg.fall_water_shallow = rf("fall_water_shallow", cfg.fall_water_shallow);
                cfg.fall_water_stop_length = rf("fall_water_stop_length", cfg.fall_water_stop_length);
                cfg.fall_water_surface_impact = rf("fall_water_surface_impact", cfg.fall_water_surface_impact);
                cfg.rad_depth_ref = rf("rad_depth_ref", cfg.rad_depth_ref);
                cfg.rad_depth_floor = rf("rad_depth_floor", cfg.rad_depth_floor);
                cfg.rad_move_bonus = rf("rad_move_bonus", cfg.rad_move_bonus);
                cfg.rad_move_speed = rf("rad_move_speed", cfg.rad_move_speed);
                cfg.drops_rise = rf("drops_rise", cfg.drops_rise);
                cfg.drops_fall = rf("drops_fall", cfg.drops_fall);
            }
        }
        // The defaults above are shipping values, not placeholders: wading, water footsteps
        // and the water-cushioned landing cost nothing and are unconditional (DESIGN2 section 7),
        // so a missing section must not disable them.
        clamp(cfg.wade_speed_min, 0.05f, 1.f);
        cfg.fall_water_shallow = _max(cfg.fall_water_shallow, 0.f);
        cfg.fall_water_stop_length = _max(cfg.fall_water_stop_length, 0.1f);
        clamp(cfg.fall_water_surface_impact, 0.f, 1.f);
        clamp(cfg.rad_depth_floor, 0.f, 1.f);
        cfg.wade_full = _max(cfg.wade_full, cfg.ankle + 0.05f);
        cfg.entry_speed_max = _max(cfg.entry_speed_max, cfg.entry_speed_min + 0.1f);
    }
    return cfg;
}

// Metres of water over the feet, 0 where they are dry, and the height of its surface. Asked of the column and not of the
// bare field: a cellar or a lower floor under some other sheet of water is dry, and so is a bridge over it. On the season's
// ice that holds, the feet are over the water, not in it; a man who went through stands in a hole, where it does not.
inline float da_water_over(const Fvector& feet, float& surface, env::WaterProbe& probe)
{
    const env::WaterMap& water = *env::frame().water.map;
    float bed;
    if (!water.Valid() || !water.ColumnAt(feet, surface, bed, &probe))
        return 0.f;
    const float depth = surface - feet.y;
    return depth < 0.12f && da_ice_holds({feet.x, surface, feet.z}) ? 0.f : depth;
}

// One splash per spot per quarter second. A body sliding into water fires a contact every
// physics step and both feet land inside the same puddle; env::Water::Ring folds its
// rings exactly this way, and the particle has to be folded with them or a single entry
// spawns a dozen systems.
inline void da_water_splash(const Fvector& pos, const shared_str& ps_name)
{
    static Fvector last_pos{};
    static float last_time{-1.f};

    const float now = Device.fTimeGlobal;
    // The statics outlive the level; fTimeGlobal does not. A negative delta means the clock
    // restarted under us, i.e. a new level - not a repeat of the splash we folded last time.
    const float since = now - last_time;
    if (last_time > 0.f && since >= 0.f && since < 0.25f && last_pos.distance_to_sqr(pos) < 0.35f * 0.35f)
        return;
    last_pos = pos;
    last_time = now;

    if (!ps_name.size() || da_particle_suppressed(ps_name.c_str()))
        return;
    // A name that is not in particles.xr yields a null visual, which CParticlesObject already
    // survives with a log line - but the object itself must still be checked before use.
    CParticlesObject* ps = CParticlesObject::Create(ps_name.c_str(), TRUE);
    if (!ps)
        return;

    Fmatrix xform;
    xform.identity();
    xform.k.set(0.f, 1.f, 0.f);
    Fvector::generate_orthonormal_basis(xform.k, xform.j, xform.i);
    xform.c.set(pos);
    ps->UpdateParent(xform, Fvector().set(0.f, 0.f, 0.f));
    g_pGamePersistent->ps_schedule_play(ps);
}
