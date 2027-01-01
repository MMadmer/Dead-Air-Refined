// Copyright (c) 2026 Grizzly
// Released under the MIT licence, see License.txt

#pragma once

// Water response of the procedural puddles to bullets and explosions. Data lives in
// dead_air_x64_water.ltx, over configs\engine\water_response.ltx: the material
// name routes a puddle hit into the game's own bullet-x-water pair, the particle names
// are the game's own hit_fx set. Header-only: both the bullet manager and the explosive
// share one lazily loaded copy.

#include "xrCore/Tuning.h"
#include "xrCore/xr_ini.h"
#include "xrEngine/IGame_Persistent.h"
#include "xrEngine/Environment.h"
#include "xrMaterialSystem/GameMtlLib.h"
#include "object/Level.h"
#include "xrCDB/xr_area.h"
#include "xrCDB/xr_collide_defs.h"
#include "xrEngine/env/EnvironmentFrame.h"
#include "xrEngine/env/Water.h"
#include "xrEngine/IGame_Level.h"

struct SDaWaterImpactCfg
{
    shared_str material;
    float mask_threshold;
    float ring_radius_bullet;
    float ring_radius_scale;
    float drain_radius_scale;
    float drain_radius_min;
    float drain_radius_max;
    float deep_threshold;
    float mid_threshold;
    // Rings from feet and bodies (surface_fx.cpp).
    float ring_radius_step;
    float ring_radius_object_min;
    float ring_radius_object_max;
    float ring_object_threshold;
    float ring_object_velocity;
    float ring_distance;
    shared_str ps_fountain;
    shared_str ps_hit_big;
    shared_str ps_distort_big;
    shared_str ps_hit;
    float ice, sunk, at_surface;
    bool enabled;

    void Read(const Tuning::Section& in)
    {
        in(material, "material");
        in(mask_threshold, "mask_threshold");
        in(ring_radius_bullet, "ring_radius_bullet");
        in(ring_radius_scale, "ring_radius_scale");
        in(drain_radius_scale, "drain_radius_scale");
        in(drain_radius_min, "drain_radius_min");
        in(drain_radius_max, "drain_radius_max");
        in(deep_threshold, "deep_threshold");
        in(mid_threshold, "mid_threshold");
        in(ring_radius_step, "ring_radius_step");
        in(ring_radius_object_min, "ring_radius_object_min");
        in(ring_radius_object_max, "ring_radius_object_max");
        in(ring_object_threshold, "ring_object_threshold");
        in(ring_object_velocity, "ring_object_velocity");
        in(ring_distance, "ring_distance");
        in(ps_fountain, "ps_fountain");
        in(ps_hit_big, "ps_hit_big");
        in(ps_distort_big, "ps_distort_big");
        in(ps_hit, "ps_hit");
        in(ice, "ice");
        in(sunk, "sunk", 0.f);
        in(at_surface, "at_surface", 0.f);
    }
};
inline const Tuning::Table<SDaWaterImpactCfg> g_water_response{"engine_water_response"};

inline const SDaWaterImpactCfg& da_water_impact_cfg()
{
    static SDaWaterImpactCfg cfg;
    static bool loaded = false;
    if (!loaded)
    {
        loaded = true;
        cfg = *g_water_response;
        string_path path;
        FS.update_path(path, "$game_config$", "dead_air_x64_water.ltx");
        if (FS.exist(path))
        {
            CInifile ini(path, TRUE);
            if (ini.section_exist("water_impact"))
            {
                const auto rf = [&](pcstr line, float def) {
                    return ini.line_exist("water_impact", line) ? ini.r_float("water_impact", line) : def;
                };
                const auto rs = [&](pcstr line, const shared_str& def) {
                    return ini.line_exist("water_impact", line) ? ini.r_string("water_impact", line) : def;
                };
                cfg.material = rs("material", cfg.material);
                cfg.mask_threshold = rf("mask_threshold", cfg.mask_threshold);
                cfg.ring_radius_bullet = rf("ring_radius_bullet", cfg.ring_radius_bullet);
                cfg.ring_radius_scale = rf("ring_radius_scale", cfg.ring_radius_scale);
                cfg.drain_radius_scale = rf("drain_radius_scale", cfg.drain_radius_scale);
                cfg.drain_radius_min = rf("drain_radius_min", cfg.drain_radius_min);
                cfg.drain_radius_max = rf("drain_radius_max", cfg.drain_radius_max);
                cfg.deep_threshold = rf("deep_threshold", cfg.deep_threshold);
                cfg.mid_threshold = rf("mid_threshold", cfg.mid_threshold);
                cfg.ring_radius_step = rf("ring_radius_step", cfg.ring_radius_step);
                cfg.ring_radius_object_min = rf("ring_radius_object_min", cfg.ring_radius_object_min);
                cfg.ring_radius_object_max = rf("ring_radius_object_max", cfg.ring_radius_object_max);
                cfg.ring_object_threshold = rf("ring_object_threshold", cfg.ring_object_threshold);
                cfg.ring_object_velocity = rf("ring_object_velocity", cfg.ring_object_velocity);
                cfg.ring_distance = rf("ring_distance", cfg.ring_distance);
                cfg.ps_fountain = rs("ps_fountain", cfg.ps_fountain);
                cfg.ps_hit_big = rs("ps_hit_big", cfg.ps_hit_big);
                cfg.ps_distort_big = rs("ps_distort_big", cfg.ps_distort_big);
                cfg.ps_hit = rs("ps_hit", cfg.ps_hit);
                cfg.enabled = true;
            }
        }
        if (!cfg.enabled)
            Msg("! [water] dead_air_x64_water.ltx not found - puddle impact response disabled");
    }
    return cfg;
}

// Where a hit lands in water, and the point on the surface the ring belongs to: on a liquid
// material (a lake, a river) the spot itself; on the procedural rain puddle the spot; and
// under a liquid surface - a foot on the lake floor, a body that sank to it: the water mesh
// is passable, so what touches the bottom reports the bottom's material - the point straight
// above on that surface. Water is water; every response treats them alike, except that open
// water never dries. mtl_idx may be GAMEMTL_NONE_IDX or negative.
// Frozen water is not water to these responses: on ice a step, a bullet or a body makes no ring and no
// splash (env::WaterMap::IceAt, the season's ice keys - the same rule water.ps draws the ice by).
inline bool da_water_open_at(const Fvector& surface)
{
    return env::frame().water.map->IceAt(surface) <= g_water_response->ice;
}

inline bool da_water_surface(const Fvector& pos, int mtl_idx, float ground_ny, Fvector& surface)
{
    surface = pos;
    if (mtl_idx >= 0 && mtl_idx < int(GMLib.CountMaterial()))
        if (const SGameMtl* m = GMLib.GetMaterialByIdx(u16(mtl_idx)); m && m->Flags.test(SGameMtl::flLiquid))
            return da_water_open_at(surface);
    if (env::frame().PuddleAt(pos, ground_ny) > da_water_impact_cfg().mask_threshold)
        return true;
    if (!g_pGameLevel)
        return false;
    // The surface above the spot, looked for both ways: down from well above (the
    // face of a surface that faces up) and up from the spot (a surface wound the other way;
    // the static query culls back faces, so only one of the two can see a given mesh).
    auto& space = Level().ObjectSpace;
    const auto liquid_hit = [&](const collide::rq_result& rq) {
        const CDB::TRI& tri = space.GetStaticTris()[rq.element];
        const SGameMtl* m = GMLib.GetMaterialByIdx(u16(tri.face.material));
        return m && m->Flags.test(SGameMtl::flLiquid);
    };
    const float sunk = g_water_response->sunk, at_surface = g_water_response->at_surface;
    collide::rq_result rq;
    Fvector from = pos;
    from.y += sunk;
    if (space.RayPick(from, Fvector{0.f, -1.f, 0.f}, sunk - at_surface, collide::rqtStatic, rq, nullptr) && liquid_hit(rq))
    {
        surface.y = from.y - rq.range;
        return da_water_open_at(surface);
    }
    from = pos;
    from.y += at_surface;
    if (space.RayPick(from, Fvector{0.f, 1.f, 0.f}, sunk, collide::rqtStatic, rq, nullptr) && liquid_hit(rq))
    {
        surface.y = from.y + rq.range;
        return da_water_open_at(surface);
    }
    return false;
}

inline bool da_water_here(const Fvector& pos, int mtl_idx, float ground_ny)
{
    Fvector surface;
    return da_water_surface(pos, mtl_idx, ground_ny, surface);
}
