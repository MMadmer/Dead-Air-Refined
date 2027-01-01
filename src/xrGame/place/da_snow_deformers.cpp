// Copyright (c) 2026 Grizzly
// Released under the MIT licence, see License.txt
//
// Everything that presses the snow (docs/dead-air/WINTER.md), as stamps for the renderer's trail maps
// and the grass push map (da_snow_stamp_add, SSnowStamp):
//   feet    - every creature in a window round the camera, every frame, wherever a sole is on the
//             snow surface or under it (the contact gate; the step manager's 'disable' gate skipped every
//             motion a creature has no step parameters for - all but walk and run for a tushkan, a rat, a
//             burer or a chimera). A planted foot packs the loose snow under it to its creature's density
//             (pack) and sinks until the packed column carries it: deep in fresh powder, a little in old
//             snow. A swinging foot that stays in the snow ploughs through it, so in deep snow the prints
//             join into a trail;
//   body    - a capsule under each body at its belly height: the low bodies (tushkans, dogs, boars)
//             plough deep snow and leave a trough (a tushkan in the deepest drift swims in it); every
//             body pushes the grass;
//   every stamp of a creature is the capsule its deformer swept since the last frame, so a fast leg
//   leaves no gaps, and none reaches deeper than its creature's reach under the snow surface (sink);
//   resting - a corpse, loot, an artefact or a prop that comes to rest leaves its footprint once, and
//             again whenever it comes back into the window, so nothing lies buried under a drift. A corpse
//             presses the snow by its weight (its creature's pack) into an irregular hollow, and the snow
//             round it is churned by the fall: lumps and scuffs, never a clean pit of its boxes;
//   craters - an explosion near the ground blows an irregular hole.
// A body in the air presses nothing. Radii, belly heights and sink depths per creature class are data ([snow_deformers]
// of dead_air_x64_seasons.ltx) over configs\engine\snow_prints.ltx, and a creature may say its own (the row `snow` of its kind).

#include "StdAfx.h"
#include "object/da_snow_deformers.h"
#include "level/da_snow_profile.h"
#include "object/entity_alive.h"
#include "object/Level.h"
#include "object/PhysicsShellHolder.h"
#include "object/presence.h"
#include "level/xms_level_dress.h"
#include "xrPhysics/PhysicsShell.h"
#include "xrEngine/da_snow_field.h"
#include "creature/ai/monsters/basemonster/base_monster.h"
#include "creature/ai/monsters/creature_kind.h"
#include "creature/ai/stalker/ai_stalker.h"
#include "player/Actor.h"
#include "base/actor_defs.h"
#include "place/ZoneCampfire.h"
#include "place/standing_foot.h"
#include "creature/ai/monsters/creature_traits.h"
#include "object/Entity.h"
#include "object/GameObject.h"
#include "xrEngine/IGame_Level.h"
#include "xrEngine/IGame_Persistent.h"
#include "xrEngine/xr_object_list.h"
#include "xrCore/Tuning.h"

#include <array>

namespace
{
// The data of configs\engine\snow_prints.ltx.
struct SnowPrints
{
    float window; // the renderer's fine trail window at its largest, with room for its coarse persistence map
    float contact, under_roof, under_cover;
    float depth_least, over_surface, print_depth_least;
    u32 creature_reserve;
    float foot_jump, foot_sharp, body_jump, body_sharp, small_body;
    float fall_leg, fall_leg_small, fall_body, fall_body_small;
    float belly_wounded, belly_crouched, belly_low;

    void Read(const Tuning::Section& in)
    {
        in(window, "window");
        in(contact, "contact");
        in(under_roof, "under_roof");
        in(under_cover, "under_cover");
        in(depth_least, "depth_least");
        in(over_surface, "over_surface");
        in(print_depth_least, "print_depth_least");
        in(creature_reserve, "creature_reserve");
        in(foot_jump, "foot_jump");
        in(foot_sharp, "foot_sharp");
        in(body_jump, "body_jump");
        in(body_sharp, "body_sharp");
        in(small_body, "small_body");
        in(fall_leg, "fall_leg");
        in(fall_leg_small, "fall_leg_small");
        in(fall_body, "fall_body");
        in(fall_body_small, "fall_body_small");
        in(belly_wounded, "belly_wounded");
        in(belly_crouched, "belly_crouched");
        in(belly_low, "belly_low");
    }
};
const Tuning::Table<SnowPrints> g_snow_prints{"engine_snow_prints"};

// Most stamps one resting object leaves, and most elements of one in motion.
constexpr u32 rest_stamps_max = 48;
constexpr u32 moving_elements = 16;

struct SnowCreatures
{
    SnowProfile usual;
    xr_vector<std::pair<CLASS_ID, SnowProfile>> classes;

    void Read(const Tuning::Section& in)
    {
        in.each([&](const pcstr name, const pcstr words) {
            const SnowProfile said = SnowProfile::read(words, {}).value_or(SnowProfile{});
            if (0 == xr_strcmp(name, "usual"))
                usual = said;
            else
                classes.emplace_back(TEXT2CLSID(name), said);
        });
    }
};
const Tuning::Table<SnowCreatures> g_snow_creatures{"engine_snow_creatures"};

// What comes to rest. Every preset's fine window holds one of the rings.
struct SnowRest
{
    std::array<float, 2> rings;
    float scan, height, moved;
    u32 scan_prints;
    float pack_least, pack_mass;
    Fvector2 pack;
    int discs_most;
    Fvector2 corpse_step;
    float corpse_disc, corpse_disc_least, corpse_sink, corpse_shift;
    Fvector2 corpse_size, corpse_sharp, thing_step;
    float thing_step_width, thing_disc, thing_disc_least;
    u32 scuffs;
    float scuff_reach;
    Fvector2 scuff_height, scuff_radius, scuff_sharp, scuff_fall;

    void Read(const Tuning::Section& in)
    {
        in(rings, "rings");
        in(scan, "scan");
        in(height, "height");
        in(moved, "moved");
        in(scan_prints, "scan_prints");
        in(pack_least, "pack_least");
        in(pack_mass, "pack_mass");
        in(pack, "pack", 0.f, 917.f);
        in(discs_most, "discs_most", 1, 64);
        in(corpse_step, "corpse_step", 0.01f, 10.f);
        in(corpse_disc, "corpse_disc");
        in(corpse_disc_least, "corpse_disc_least");
        in(corpse_sink, "corpse_sink");
        in(corpse_shift, "corpse_shift");
        in(corpse_size, "corpse_size", 0.f, 10.f);
        in(corpse_sharp, "corpse_sharp", 0.f, 1.f);
        in(thing_step, "thing_step", 0.01f, 10.f);
        in(thing_step_width, "thing_step_width");
        in(thing_disc, "thing_disc");
        in(thing_disc_least, "thing_disc_least");
        in(scuffs, "scuffs", 0, rest_stamps_max - 8);
        in(scuff_reach, "scuff_reach");
        in(scuff_height, "scuff_height", 0.f, 10.f);
        in(scuff_radius, "scuff_radius", 0.f, 10.f);
        in(scuff_sharp, "scuff_sharp", 0.f, 1.f);
        in(scuff_fall, "scuff_fall", 0.f, 1.f);
    }
};
const Tuning::Table<SnowRest> g_snow_rest{"engine_snow_rest"};

struct SnowFurrow
{
    float scan, window, height;
    u32 things;
    float slowest, jump, upright;
    Fvector2 half;
    float half_usual, sharp, fall;

    void Read(const Tuning::Section& in)
    {
        in(scan, "scan");
        in(window, "window");
        in(height, "height");
        in(things, "things");
        in(slowest, "slowest");
        in(jump, "jump");
        in(upright, "upright");
        in(half, "half", 0.f, 10.f);
        in(half_usual, "half_usual");
        in(sharp, "sharp");
        in(fall, "fall");
    }
};
const Tuning::Table<SnowFurrow> g_snow_furrow{"engine_snow_moving"};

struct SnowCrater
{
    float of_blast;
    Fvector2 radius;
    float air, core, sharp;
    int lobes;
    float lobe_turn;
    Fvector2 lobe_away, lobe_size;

    void Read(const Tuning::Section& in)
    {
        in(of_blast, "of_blast");
        in(radius, "radius", 0.01f, 100.f);
        in(air, "air");
        in(core, "core");
        in(sharp, "sharp");
        in(lobes, "lobes", 0, 64);
        in(lobe_turn, "lobe_turn");
        in(lobe_away, "lobe_away", 0.f, 10.f);
        in(lobe_size, "lobe_size", 0.f, 10.f);
    }
};
const Tuning::Table<SnowCrater> g_snow_crater{"engine_snow_crater"};

struct SnowBullet
{
    float window, flattest, back, of_mark;
    Fvector2 radius;
    float on_roof, sharp, dent_depth, dent_size;

    void Read(const Tuning::Section& in)
    {
        in(window, "window");
        in(flattest, "flattest", 0.001f, 1.f);
        in(back, "back");
        in(of_mark, "of_mark");
        in(radius, "radius", 0.f, 1.f);
        in(on_roof, "on_roof");
        in(sharp, "sharp");
        in(dent_depth, "dent_depth");
        in(dent_size, "dent_size");
    }
};
const Tuning::Table<SnowBullet> g_snow_bullet{"engine_snow_bullet"};

struct SnowThaw
{
    float window, pit, pit_melted, pit_sharp, dust;
    float thaw, thawed, thaw_sharp;
    float bed, on_wood;

    void Read(const Tuning::Section& in)
    {
        in(window, "window");
        in(pit, "pit");
        in(pit_melted, "pit_melted");
        in(pit_sharp, "pit_sharp");
        in(dust, "dust");
        in(thaw, "thaw");
        in(thawed, "thawed");
        in(thaw_sharp, "thaw_sharp");
        in(bed, "bed", 0.01f);
        in(on_wood, "on_wood");
    }
};
const Tuning::Table<SnowThaw> g_snow_thaw{"engine_snow_fires"};

struct SnowTrodden
{
    static constexpr u32 wave_count = 4;

    float window, pack;
    u32 prints_most;
    float slope, ragged;
    std::array<float, wave_count> wave_weight, waves;
    float core_least, sharp, lobe;
    Fvector2 lobe_radius;
    float lobe_step;
    Ivector2 lobes;
    float lobe_shift, trail_every;
    Ivector2 trails;
    float trail_turn, trail_bend;
    u32 trail_steps, trail_steps_more;
    float stride, side, foot, step_every;
    Ivector2 steps;
    float step_out, step_out_more, step_aside;

    void Read(const Tuning::Section& in)
    {
        in(window, "window");
        in(pack, "pack");
        in(prints_most, "prints_most");
        in(slope, "slope");
        in(ragged, "ragged");
        in(wave_weight, "wave_weight", 0.01f, 100.f);
        in(waves, "waves");
        in(core_least, "core_least");
        in(sharp, "sharp");
        in(lobe, "lobe");
        in(lobe_radius, "lobe_radius", 0.01f, 100.f);
        in(lobe_step, "lobe_step", 0.01f);
        in(lobes, "lobes", 1, 1024);
        in(lobe_shift, "lobe_shift");
        in(trail_every, "trail_every", 0.01f);
        in(trails, "trails", 0, 1024);
        in(trail_turn, "trail_turn");
        in(trail_bend, "trail_bend");
        in(trail_steps, "trail_steps");
        in(trail_steps_more, "trail_steps_more");
        in(stride, "stride");
        in(side, "side");
        in(foot, "foot");
        in(step_every, "step_every", 0.01f);
        in(steps, "steps", 0, 1024);
        in(step_out, "step_out");
        in(step_out_more, "step_out_more");
        in(step_aside, "step_aside");
    }
};
const Tuning::Table<SnowTrodden> g_snow_trodden{"engine_snow_trodden"};

xr_node_hash_map<CLASS_ID, SnowProfile> g_profiles;
bool g_profiles_loaded = false;

void load_profiles()
{
    g_profiles_loaded = true;
    g_profiles.clear();
    for (const auto& [id, said] : g_snow_creatures->classes)
        g_profiles[id] = said;

    string_path path;
    FS.update_path(path, "$game_config$", "dead_air_x64_seasons.ltx");
    if (!FS.exist(path))
        return;
    const CInifile ini(path, TRUE);
    if (!ini.section_exist("snow_deformers"))
        return;
    // <class id> = foot radius, body radius, belly height [, reach [, pack]]  |  none
    for (const auto& item : ini.r_section("snow_deformers").Data)
    {
        if (!item.first.size() || !item.second.size())
            continue;
        const CLASS_ID id = TEXT2CLSID(item.first.c_str());
        const auto known = g_profiles.find(id);
        const SnowProfile& base = known != g_profiles.end() ? known->second : g_snow_creatures->usual;
        const std::optional<SnowProfile> own = SnowProfile::read(item.second.c_str(), base);
        if (!own)
        {
            Msg("! [snow] [snow_deformers] %s: expected 'foot radius, body radius, belly height[, reach[, pack]]' or "
                "'none'",
                item.first.c_str());
            continue;
        }
        g_profiles[id] = *own;
    }
}

// What the rows of a creature say of it goes before its class.
const SnowProfile& profile_of(CPhysicsShellHolder& e)
{
    if (CBaseMonster* const monster = e.cast_base_monster())
    {
        if (const std::optional<SnowProfile>& own = monster->kind().traits.snow)
            return *own;
    }

    if (!g_profiles_loaded)
        load_profiles();
    const auto it = g_profiles.find(e.CLS_ID);
    return it != g_profiles.end() ? it->second : g_snow_creatures->usual;
}

struct SResting
{
    Fvector pos;
    u32 scan;
    u32 ring;
};
xr_flat_hash_map<u16, SResting> g_resting;
u32 g_scan = 0;
float g_next_scan = 0.f;
bool g_was_active = false;

// What moves: each element's box bottom last frame.
struct SMoving
{
    Fvector bottom[moving_elements];
    u32 count = 0;
    bool fresh = true;
};
xr_node_hash_map<u16, SMoving> g_moving;
float g_next_moving = 0.f;

// The topmost surface under a point, conservatively: the lowest of the four texels round it, so a foot
// beside a wall reads the ground and not the wall top.
float lowest_under(const SSnowField& f, const xr_vector<float>& map, float x, float z)
{
    const float fx = (x - f.origin.x) / f.texel - 0.5f;
    const float fz = (z - f.origin.y) / f.texel - 0.5f;
    const int x0 = clampr(iFloor(fx), 0, int(f.dim_x) - 1), x1 = clampr(iFloor(fx) + 1, 0, int(f.dim_x) - 1);
    const int z0 = clampr(iFloor(fz), 0, int(f.dim_z) - 1), z1 = clampr(iFloor(fz) + 1, 0, int(f.dim_z) - 1);
    const size_t w = f.dim_x;
    return std::min(std::min(map[size_t(z0) * w + x0], map[size_t(z0) * w + x1]),
        std::min(map[size_t(z1) * w + x0], map[size_t(z1) * w + x1]));
}

float top_under(const SSnowField& f, float x, float z) { return lowest_under(f, f.top, x, z); }

// Is a deformer's bottom at y in the snow at xz: the ground's (under the lowest top round it, the depth over that) or
// a cover's (a roof, a trailer: on its own top, under the snow the shells lay there - the gate by the ground's alone
// let no foot on a sloping roof through, its lowest neighbour lying under it).
bool in_snow(const SSnowField& f, float x, float z, float y)
{
    const SnowPrints& prints = *g_snow_prints;
    const float top = top_under(f, x, z);
    if (y < top - prints.under_roof)
        return false;
    if (y <= top + da_snow_depth_at(x, z) + prints.contact)
        return true;
    if (f.cover.size() != size_t(f.dim_x) * f.dim_z)
        return false;
    const int cx = clampr(iFloor((x - f.origin.x) / f.texel), 0, int(f.dim_x) - 1);
    const int cz = clampr(iFloor((z - f.origin.y) / f.texel), 0, int(f.dim_z) - 1);
    const size_t i = size_t(cz) * f.dim_x + cx;
    // (under the metre's highest point by a slope's run over it and the beams a roof carries)
    return f.cover[i] && y >= f.top[i] - prints.under_cover &&
        y <= f.top[i] + da_snow_open_depth_at(x, z) + prints.contact;
}

// The snow over a point of the static world: on the ground or on a cover's top - a roof, a trailer.
struct SnowOver
{
    float depth{}; // none where it is all but bare
    float surface{};
    bool roof{};
};

SnowOver snow_over(const SSnowField& f, const Fvector& p)
{
    // (the surface bilinear at the very point: the lowest of the texels round it lies well under a slope's ground, and
    // everything on a slope under shallow snow reads as over the snow)
    const SnowPrints& prints = *g_snow_prints;
    const float depth = da_snow_depth_at(p.x, p.z);
    const float surface = da_snow_surface_y(p.x, p.z);
    if (depth >= prints.depth_least && p.y >= surface - depth - prints.under_roof && p.y <= surface + prints.over_surface)
        return {depth, surface, false};
    if (f.cover.size() != size_t(f.dim_x) * f.dim_z)
        return {};
    const int cx = clampr(iFloor((p.x - f.origin.x) / f.texel), 0, int(f.dim_x) - 1);
    const int cz = clampr(iFloor((p.z - f.origin.y) / f.texel), 0, int(f.dim_z) - 1);
    const size_t i = size_t(cz) * f.dim_x + cx;
    const float open = da_snow_open_depth_at(p.x, p.z);
    if (!f.cover[i] || open < prints.depth_least || p.y < f.top[i] - prints.under_cover ||
        p.y > f.top[i] + open + prints.over_surface)
        return {};
    return {open, p.y + open, true};
}

bool in_window(const Fvector& p, float radius)
{
    const Fvector& cam = Device.vCameraPosition;
    return _sqr(p.x - cam.x) + _sqr(p.z - cam.z) <= radius * radius;
}

bool in_window(const Fvector& p) { return in_window(p, g_snow_prints->window); }

u32 ring_of(const Fvector& p)
{
    const float rings[]{g_snow_prints->window, g_snow_rest->rings[0], g_snow_rest->rings[1]};
    const Fvector& cam = Device.vCameraPosition;
    const float d2 = _sqr(p.x - cam.x) + _sqr(p.z - cam.z);
    u32 ring = 0;
    for (u32 r = 0; r < 3; ++r)
        if (d2 <= rings[r] * rings[r])
            ring = r + 1;
    return ring; // 0 = outside, 3 = innermost
}

SSnowStamp make_stamp(
    float x, float z, float foot_y, float radius, float sharp, const Fvector2& push, u32 kind, float sink = 0.f)
{
    SSnowStamp s;
    s.xz.set(x, z);
    s.foot_y = foot_y;
    s.radius = radius;
    s.sharp = sharp;
    s.push = push;
    s.kind = kind;
    s.sink = sink;
    s.xz0 = s.xz;
    s.foot_y0 = foot_y;
    return s;
}

void stamp(float x, float z, float foot_y, float radius, float sharp, const Fvector2& push, u32 kind, float sink = 0.f)
{
    da_snow_stamp_add(make_stamp(x, z, foot_y, radius, sharp, push, kind, sink));
}

// A deformer of a living creature: the capsule swept since the last frame from `from` to `to` (their y the
// deformer's bottom), packing (pack) or ploughing (fall) the snow.
void stamp_swept(const Fvector& from, const Fvector& to, float radius, float sharp, const Fvector2& push, u32 kind,
    float sink, float pack, float fall)
{
    SSnowStamp s = make_stamp(to.x, to.z, to.y, radius, sharp, push, kind, sink);
    s.xz0.set(from.x, from.z);
    s.foot_y0 = from.y;
    s.pack = pack;
    s.fall = fall;
    da_snow_stamp_add(s);
}

// The footprint of a resting object, laid whole or not at all.
struct SRestPrint
{
    SSnowStamp s[rest_stamps_max];
    u32 count = 0;
};

// False when the frame's list ran full: a print cut off there is laid again by a later scan.
bool lay_print(const SRestPrint& print)
{
    for (u32 i = 0; i < print.count; ++i)
        if (!da_snow_stamp_add(print.s[i]))
            return false;
    return true;
}

// The footprint of a resting loot item or corpse: each element's box projected on the ground, as discs
// laid over its two most horizontal axes, packing the snow under it by its weight (a rifle cut two clean
// trenches into a drift). Its physics lies on the ground under the snow: a loose object lies at the
// bottom of its own hollow, a body no more than a part of each element's height under the snow (packed by
// weight alone, a rifle went under a drift out of sight; a hollow narrower than the snow grid's cells closed
// over it again). A corpse packs it by its creature's weight, each disc a little off its place
// and size (a body is no set of boxes), and a ring of scuffs round the body churns the snow it fell into.
void plan_resting(CPhysicsShellHolder& o, SRestPrint& out)
{
    out.count = 0;
    CPhysicsShell* shell = o.PPhysicsShell();
    if (!shell)
        return;
    CEntityAlive* const corpse = smart_cast<CEntityAlive*>(&o);
    // Only loot sinks into a hollow of its own, to be found again; a prop - a crate, a plank, a barrel, a cart - lies
    // in the snow up to its sides: it fell or stood there before the snow, which drifted against it. (Its hollow, a
    // bare floor a hand wider than its box, read as a pit round it, under a cart's body the bare ground.) Moving, it
    // ploughs its furrow all the same.
    if (!corpse && !o.cast_inventory_item())
        return;
    const SnowRest& rest = *g_snow_rest;
    const float pack = corpse ? profile_of(*corpse).pack :
                                clampr(rest.pack_least + rest.pack_mass * shell->getMass(), rest.pack.x, rest.pack.y);
    // a corpse keeps room for its scuffs
    const u32 scuffs = rest.scuffs;
    u32 budget = corpse ? rest_stamps_max - scuffs : rest_stamps_max;
    // the same irregularity every time the body is stamped again
    u32 seed = u32(o.ID()) * 2654435761u + 0x9E3779B9u;
    const auto rnd = [&seed](float lo, float hi) {
        seed = seed * 1664525u + 1013904223u;
        return lo + (hi - lo) * float(seed >> 8) * (1.f / 16777216.f);
    };
    Fbox2 area;
    area.invalidate();
    float lowest = flt_max;
    const u16 count = shell->get_ElementsNumber();
    const Fvector2 still{0.f, 0.f};
    for (u16 i = 0; i < count && budget; ++i)
    {
        CPhysicsElement* e = shell->get_ElementByStoreOrder(i);
        if (!e)
            continue;
        Fvector sz, c;
        e->get_Box(sz, c);
        const Fmatrix& X = e->XFORM();
        const Fvector axes[3] = {X.i, X.j, X.k};
        float bottom = c.y;
        float span[3];
        for (int k = 0; k < 3; ++k)
        {
            bottom -= _abs(axes[k].y) * sz[k] * 0.5f;
            span[k] = _sqrt(_sqr(axes[k].x) + _sqr(axes[k].z)) * sz[k];
        }
        // The two axes that lie flattest carry the footprint.
        int a = 0, b = 1;
        if (span[2] > span[a])
            a = 2;
        b = (a == 0) ? 1 : 0;
        for (int k = 0; k < 3; ++k)
            if (k != a && span[k] > span[b])
                b = k;
        // A loose object's discs lie dense enough that their flat floors (the stamp's dist^8 walls, flat out to 0.65 of
        // the radius) join over its whole box: sparse, a standing barrel rolled away left a clover of four bare holes.
        const float width = std::min(span[a], span[b]);
        const float step = corpse ? clampr(width, rest.corpse_step.x, rest.corpse_step.y) :
                                    clampr(rest.thing_step_width * width, rest.thing_step.x, rest.thing_step.y);
        const int na = clampr(iCeil(span[a] / step), 1, rest.discs_most), nb = clampr(iCeil(span[b] / step), 1, rest.discs_most);
        const float cell = std::max(span[a] / float(na), span[b] / float(nb));
        const float r = corpse ? std::max(rest.corpse_disc * step, rest.corpse_disc_least) :
                                 std::max(rest.thing_disc * cell, rest.thing_disc_least);
        for (int ia = 0; ia < na && budget; ++ia)
            for (int ib = 0; ib < nb && budget; ++ib, --budget)
            {
                const float ta = ((float(ia) + 0.5f) / float(na) * 2.f - 1.f) * 0.5f * sz[a];
                const float tb = ((float(ib) + 0.5f) / float(nb) * 2.f - 1.f) * 0.5f * sz[b];
                float x = c.x + axes[a].x * ta + axes[b].x * tb;
                float z = c.z + axes[a].z * ta + axes[b].z * tb;
                SSnowStamp s =
                    make_stamp(x, z, bottom, r, 0.f, still, 2, corpse ? rest.corpse_sink * 2.f * (c.y - bottom) : 0.f);
                s.pack = pack;
                if (corpse)
                {
                    s.xz.x += rnd(-rest.corpse_shift, rest.corpse_shift) * step;
                    s.xz.y += rnd(-rest.corpse_shift, rest.corpse_shift) * step;
                    s.xz0 = s.xz;
                    s.radius = r * rnd(rest.corpse_size.x, rest.corpse_size.y);
                    s.sharp = rnd(rest.corpse_sharp.x, rest.corpse_sharp.y);
                    area.modify(Fvector2{s.xz.x, s.xz.y});
                    lowest = std::min(lowest, bottom);
                }
                out.s[out.count++] = s;
            }
    }
    if (!corpse || out.count == 0)
        return;
    // the scuffs: shallow ploughed patches round the body
    area.grow(rest.scuff_reach);
    for (u32 i = 0; i < scuffs; ++i)
    {
        const float x = rnd(area.min.x, area.max.x), z = rnd(area.min.y, area.max.y);
        SSnowStamp s = make_stamp(x, z, lowest + rnd(rest.scuff_height.x, rest.scuff_height.y),
            rnd(rest.scuff_radius.x, rest.scuff_radius.y), rnd(rest.scuff_sharp.x, rest.scuff_sharp.y), still, 2);
        s.fall = rnd(rest.scuff_fall.x, rest.scuff_fall.y);
        out.s[out.count++] = s;
    }
}

// The lowest point of the trunk over the body's position: a wounded stalker lies on the ground, a
// crouching actor kneels.
float belly_of(CPhysicsShellHolder& body, const SnowProfile& p)
{
    if (const CAI_Stalker* stalker = smart_cast<CAI_Stalker*>(&body); stalker && stalker->wounded())
        return g_snow_prints->belly_wounded;
    if (const CActor* actor = smart_cast<CActor*>(&body))
    {
        const u32 state = actor->MovingState();
        if (state & mcCrouch)
            return (state & mcAccel) ? g_snow_prints->belly_low : g_snow_prints->belly_crouched;
    }
    return p.belly;
}

// A loose object lying on its own: no parent, not a living creature, a physics shell in the world -
// asleep, unless the caller is the settle callback itself (the shell is still flagged active there).
bool resting_candidate(IGameObject* go, CPhysicsShellHolder*& holder, bool require_asleep = true)
{
    holder = nullptr;
    if (!go || go->H_Parent() || go->getDestroy())
        return false;
    CPhysicsShellHolder* h = smart_cast<CPhysicsShellHolder*>(go);
    if (!h)
        return false;
    // The living press the snow with their feet; their bodies come here once they are corpses.
    if (const CEntityAlive* alive = smart_cast<CEntityAlive*>(h); alive && alive->g_Alive())
        return false;
    CPhysicsShell* shell = h->PPhysicsShell();
    if (!shell || !shell->isActive() || (require_asleep && shell->isEnabled()))
        return false;
    holder = h;
    return true;
}
} // namespace

std::optional<SnowProfile> SnowProfile::read(pcstr words, const SnowProfile& base)
{
    SnowProfile p;
    p.sink = base.sink;
    p.pack = base.pack;
    if (!xr_stricmp(words, "none"))
        p.skip = true;
    else if (scan(words, p.foot_r, " ,", p.body_r, " ,", p.belly, " ,", p.sink, " ,", p.pack) < 3)
        return {};
    p.foot_r = clampr(p.foot_r, 0.f, 1.f);
    p.body_r = clampr(p.body_r, 0.f, 2.f);
    p.belly = clampr(p.belly, 0.f, 3.f);
    p.sink = clampr(p.sink, 0.f, 1.f);
    p.pack = clampr(p.pack, 0.f, 917.f);
    return p;
}

const SnowProfile& SnowProfile::usual() { return g_snow_creatures->usual; }

const SnowProfile& da_snow_profile_of(CPhysicsShellHolder& creature) { return profile_of(creature); }

CPhysicsShellHolder* da_snow_in_motion(IGameObject* object)
{
    CPhysicsShellHolder* const h = object ? smart_cast<CPhysicsShellHolder*>(object) : nullptr;
    if (!h || object->H_Parent() || object->getDestroy())
        return nullptr;
    if (const CEntityAlive* const alive = smart_cast<CEntityAlive*>(h); alive && alive->g_Alive())
        return nullptr;
    const CPhysicsShell* const shell = h->PPhysicsShell();
    return shell && shell->isActive() && shell->isEnabled() ? h : nullptr;
}

void da_snow_deform_body(const Presence& body, CPhysicsShellHolder& object)
{
    const SSnowField* field = da_snow_field();
    // A vehicle ploughs the snow with the rest of the physics in motion.
    if (!field || !body.treads || body.kind == Presence::Kind::Vehicle || !in_window(body.place))
        return;
    const SnowProfile& p = profile_of(object);
    if (p.skip)
        return;

    const SnowPrints& prints = *g_snow_prints;
    const StandingFoot& standing = *g_standing_foot;
    const float body_speed = body.speed();
    for (u32 l = 0; p.foot_r > 0.f && l < body.feet_count; ++l)
    {
        const Presence::Foot& foot = body.feet[l];
        const Fvector to{foot.place.x, foot.place.y - foot.sole, foot.place.z};
        if (!in_snow(*field, to.x, to.z, to.y))
            continue;
        // A planted foot packs the snow under it and sinks; a swinging one still in the snow ploughs a furrow at
        // its own height. Swept from the last frame (a fresh body or a jump: a disc).
        const bool planted = foot.speed <= standing.share * body_speed + standing.sway;
        Fvector from{foot.was.x, foot.was.y - foot.sole, foot.was.z};
        if (from.distance_to_sqr(to) > _sqr(prints.foot_jump))
            from = to;
        stamp_swept(from, to, p.foot_r, prints.foot_sharp, foot.way, 0, p.sink, planted ? p.pack : 0.f,
            planted ? 0.f : (p.body_r < prints.small_body ? prints.fall_leg_small : prints.fall_leg));
    }

    const Fvector& pos = body.place;
    if (p.body_r > 0.f && pos.y >= top_under(*field, pos.x, pos.z) - prints.under_roof)
    {
        const float belly = belly_of(object, p);
        const Fvector to{pos.x, pos.y + belly, pos.z};
        Fvector from{body.was.x, body.was.y + belly, body.was.z};
        if (from.distance_to_sqr(to) > _sqr(prints.body_jump))
            from = to;
        stamp_swept(from, to, p.body_r, prints.body_sharp, body.way, 1, p.sink, 0.f,
            p.body_r < prints.small_body ? prints.fall_body_small : prints.fall_body);
    }
}

void da_snow_deform_crater(const Fvector& pos, float radius)
{
    const SSnowField* field = da_snow_field();
    if (!field || !da_snow_frame().active || !in_window(pos))
        return;
    const float top = top_under(*field, pos.x, pos.z);
    const float depth = da_snow_depth_at(pos.x, pos.z);
    if (pos.y < top - g_snow_prints->under_roof || depth <= 0.f)
        return;
    const SnowCrater& crater = *g_snow_crater;
    const float r = clampr(crater.of_blast * radius, crater.radius.x, crater.radius.y);
    // An air burst throws nothing off the ground.
    if (pos.y > top + depth + crater.air * r)
        return;
    const Fvector2 still{0.f, 0.f};
    // An irregular hole (the RDR2 way): a core and lobes of random reach and size, each a flat bare floor in
    // steep walls (a bowl from the centre read as a soft dimple, not a blast).
    stamp(pos.x, pos.z, top, crater.core * r, crater.sharp, still, 3);
    const int lobes = crater.lobes;
    for (int i = 0; i < lobes; ++i)
    {
        const float ang = float(i) * (PI_MUL_2 / float(lobes)) + ::Random.randF(-crater.lobe_turn, crater.lobe_turn);
        const float d = r * ::Random.randF(crater.lobe_away.x, crater.lobe_away.y);
        stamp(pos.x + _sin(ang) * d, pos.z + _cos(ang) * d, top, r * ::Random.randF(crater.lobe_size.x, crater.lobe_size.y),
            crater.sharp, still, 3);
    }
}

// A bullet's strike on the ground under the snow: the channel it bored from where it went in to where it struck, a
// few centimetres wide, with a dent where it went in; a load of shot lands as a cluster of them.
bool da_snow_deform_bullet(const Fvector& point, const Fvector& dir, float wallmark)
{
    const SSnowField* field = da_snow_field();
    const SnowBullet& bullet = *g_snow_bullet;
    if (!field || !da_snow_frame().active || !in_window(point, bullet.window))
        return false;
    const auto [depth, surface, roof] = snow_over(*field, point);
    if (depth <= 0.f)
        return false;
    // where it went in: back along its flight to the snow's surface
    const float t = std::min(std::max(surface - point.y, 0.f) / std::max(-dir.y, bullet.flattest), bullet.back);
    Fvector in;
    in.mad(point, dir, -t);
    // (wider on a roof: the roof map's texels are the near trail window's 4.7 cm)
    const float r = clampr(bullet.of_mark * wallmark, bullet.radius.x, bullet.radius.y) * (roof ? bullet.on_roof : 1.f);
    const Fvector2 still{0.f, 0.f};
    SSnowStamp s = make_stamp(point.x, point.z, point.y, r, bullet.sharp, still, 3);
    s.xz0.set(in.x, in.z);
    s.foot_y0 = in.y;
    da_snow_stamp_add(s);
    return da_snow_stamp_add(make_stamp(in.x, in.z, in.y - bullet.dent_depth, bullet.dent_size * r, bullet.sharp, still, 3));
}

namespace
{
// The physics in motion (an enabled shell, no parent, no living creature) round the camera: each element's box
// bottom swept from the last frame ploughs a furrow at its own height, a part of the snow over it falling back -
// a barrel rolling, a crate pushed, a body dragged or kicked. At rest again, the settle callback lays its print.
void moving_frame(const SSnowField& field)
{
    const SnowFurrow& moving = *g_snow_furrow;
    const float now = Device.fTimeGlobal;
    if (now >= g_next_moving && g_pGamePersistent)
    {
        g_next_moving = now + moving.scan;
        static xr_vector<ISpatial*> found;
        found.clear();
        g_pGamePersistent->SpatialSpace.q_box(found, STYPE_COLLIDEABLE, Device.vCameraPosition,
            Fvector{moving.window, moving.height, moving.window});
        for (auto& [id, m] : g_moving)
            m.count = u32(-1); // not seen yet in this scan
        for (ISpatial* s : found)
        {
            const CPhysicsShellHolder* h = da_snow_in_motion(s->dcast_GameObject());
            if (!h || (g_moving.size() >= moving.things && !g_moving.count(h->ID())))
                continue;
            SMoving& m = g_moving[h->ID()];
            if (m.count == u32(-1))
                m.count = 0;
        }
        for (auto it = g_moving.begin(); it != g_moving.end();)
            it = it->second.count == u32(-1) ? g_moving.erase(it) : std::next(it);
    }
    for (auto it = g_moving.begin(); it != g_moving.end();)
    {
        CPhysicsShellHolder* h = smart_cast<CPhysicsShellHolder*>(Level().Objects.net_Find(it->first));
        CPhysicsShell* shell = h ? h->PPhysicsShell() : nullptr;
        if (!shell || !shell->isActive() || !shell->isEnabled() || h->H_Parent())
        {
            it = g_moving.erase(it);
            continue;
        }
        SMoving& m = it->second;
        const u16 count = std::min<u16>(shell->get_ElementsNumber(), u16(moving_elements));
        const bool fresh = m.fresh || m.count != count;
        m.count = count;
        m.fresh = false;
        for (u16 i = 0; i < count && da_snow_stamps_room() > g_snow_prints->creature_reserve / 2; ++i)
        {
            CPhysicsElement* e = shell->get_ElementByStoreOrder(i);
            if (!e)
                continue;
            Fvector sz, c;
            e->get_Box(sz, c);
            const Fmatrix& X = e->XFORM();
            const Fvector axes[3] = {X.i, X.j, X.k};
            float bottom = c.y, half = flt_max;
            for (int k = 0; k < 3; ++k)
            {
                bottom -= _abs(axes[k].y) * sz[k] * 0.5f;
                // the footprint's half width: the narrower of the flattest axes
                if (_abs(axes[k].y) < moving.upright)
                    half = std::min(half, 0.5f * _sqrt(_sqr(axes[k].x) + _sqr(axes[k].z)) * sz[k]);
            }
            const Fvector to{c.x, bottom, c.z};
            Fvector from = fresh ? to : m.bottom[i];
            m.bottom[i] = to;
            if (from.distance_to_sqr(to) > _sqr(moving.jump))
                from = to;
            // (a prop settling after a load or jittering where it lies creeps by millimetres a frame: it ploughed a bare
            // pit round every crate; a barrel rolling or a body dragged goes faster)
            const float dt = std::max(Device.fTimeDelta, 1e-3f);
            if (from.distance_to_sqr(to) < _sqr(moving.slowest * dt))
                continue;
            if (!in_snow(field, to.x, to.z, bottom))
                continue;
            const Fvector2 push{(to.x - from.x) / dt, (to.z - from.z) / dt};
            stamp_swept(from, to, clampr(half == flt_max ? moving.half_usual : half, moving.half.x, moving.half.y), moving.sharp,
                push, 1, 0.f, 0.f, moving.fall);
        }
        ++it;
    }
}

// The campfires: the pit itself never holds more than a dusting (the fire can be lit, its logs and stones show), and
// a lit one thaws the snow round it over a minute and a half - bare in the pit, thinner and thinner outwards, a
// bowl of melt with no edge. What melted comes back only with fresh snow.
void campfires_frame(const SSnowField& field)
{
    const SnowThaw& fires = *g_snow_thaw;
    const SnowPrints& prints = *g_snow_prints;
    const Fvector2 still{0.f, 0.f};
    for (CZoneCampfire* fire : CZoneCampfire::all())
    {
        const Fvector& p = fire->Position();
        if (!in_window(p, fires.window))
            continue;
        const float top = top_under(field, p.x, p.z);
        const float depth = da_snow_depth_at(p.x, p.z);
        if (depth < prints.print_depth_least || p.y < top - prints.under_roof)
            continue;
        const float melt = fire->snow_melt();
        const float dust = std::min(depth, fires.dust);
        // (sink 1: a bowl, the thaw's soft slope - not a crater's steep walls)
        stamp(p.x, p.z, top + dust * (1.f - melt), fires.pit + fires.pit_melted * melt, fires.pit_sharp, still, 3, 1.f);
        if (melt > 0.f)
            stamp(p.x, p.z, top + depth * (1.f - fires.thawed * melt), fires.pit + (fires.thaw - fires.pit) * melt,
                fires.thaw_sharp, still, 3, 1.f);
    }
}

// A repeatable random number in [0, 1) of a seed and an index.
float hash01(u32 seed, u32 i)
{
    u32 h = seed ^ (i * 0x9e3779b9U);
    h ^= h >> 16;
    h *= 0x7feb352dU;
    h ^= h >> 15;
    h *= 0x846ca68bU;
    h ^= h >> 16;
    return float(h >> 8) * (1.f / 16777216.f);
}

// A packing foot at xz, on the surface under it: nothing where there is no snow, or where the surface there is a
// roof over the patch (`ref_y` the patch's height, `off` how far out from it the foot stands: a slope's allowance).
void trodden_print(const SSnowField& field, float x, float z, float ref_y, float off, float radius, float sharp, u32& budget)
{
    if (!budget)
        return;
    const float foot = top_under(field, x, z);
    if (foot > ref_y + g_snow_prints->under_roof + g_snow_trodden->slope * off ||
        da_snow_depth_at(x, z) < g_snow_prints->print_depth_least)
        return;
    SSnowStamp s = make_stamp(x, z, foot, radius, sharp, Fvector2{0.f, 0.f}, 0);
    s.pack = g_snow_trodden->pack;
    if (da_snow_stamp_add(s))
        --budget;
}

// Trodden snow (a module's `[trodden:]` in overlay.things): the snow packed as feet pack it, inside an outline that
// wanders - nobody treads a true circle -, with a few prints out past it where the feet went on. Stamped every frame
// as a standing foot is, so fresh snow never fills it; the seed keeps its edge where it was.
void trodden_frame(const SSnowField& field, const XMS::LevelTrodden& t, u32 seed)
{
    const SnowTrodden& trodden = *g_snow_trodden;
    const SnowPrints& prints = *g_snow_prints;
    const Fvector2 a{t.position.x, t.position.z}, b{t.to.x, t.to.z};
    Fvector2 dir{b.x - a.x, b.y - a.y};
    const float len = dir.magnitude();
    if (!in_window(t.position, trodden.window + len + t.radius))
        return;
    if (len > 1e-3f)
        dir.div(len);
    else
        dir.set(1.f, 0.f);
    const Fvector2 n{-dir.y, dir.x};
    const float r = t.radius;
    const float lobe = clampr(r * trodden.lobe, trodden.lobe_radius.x, trodden.lobe_radius.y);
    const float perimeter = 2.f * len + PI_MUL_2 * r;
    // The outline's wander: a few slow waves round it with phases of the seed, so it closes on itself.
    constexpr u32 waves = SnowTrodden::wave_count;
    float phase[waves], weight_sum = 0.f;
    for (u32 k = 0; k < waves; ++k)
    {
        phase[k] = PI_MUL_2 * hash01(seed, 1000 + k);
        weight_sum += trodden.wave_weight[k];
    }
    const auto edge = [&](float s) {
        float w = 0.f;
        for (u32 k = 0; k < waves; ++k)
            w += trodden.wave_weight[k] * _sin(PI_MUL_2 * trodden.waves[k] * s / perimeter + phase[k]);
        return r * trodden.ragged * w / weight_sum;
    };
    // The nominal outline at `s` along it: the point and the way out. Along one side, round the far end, back along
    // the other side, round the near end.
    const auto outline = [&](float s, Fvector2& point, Fvector2& out) {
        s = s - perimeter * std::floor(s / perimeter);
        const float arc = PI * r;
        if (s < len)
        {
            out = n;
            point.set(a.x + dir.x * s + n.x * r, a.y + dir.y * s + n.y * r);
            return;
        }
        if ((s -= len) < arc)
        {
            const float th = s / r;
            out.set(n.x * _cos(th) + dir.x * _sin(th), n.y * _cos(th) + dir.y * _sin(th));
            point.set(b.x + out.x * r, b.y + out.y * r);
            return;
        }
        if ((s -= arc) < len)
        {
            out.set(-n.x, -n.y);
            point.set(b.x - dir.x * s - n.x * r, b.y - dir.y * s - n.y * r);
            return;
        }
        const float th = (s - len) / r;
        out.set(-n.x * _cos(th) - dir.x * _sin(th), -n.y * _cos(th) - dir.y * _sin(th));
        point.set(a.x + out.x * r, a.y + out.y * r);
    };
    // (within what the frame has left past the creatures' reserve: the patches never starve the feet and the bodies)
    const u32 room = da_snow_stamps_room();
    u32 budget = std::min(trodden.prints_most, room > prints.creature_reserve ? room - prints.creature_reserve : 0u);
    const float ref_y = t.position.y;
    // the floor: the core, then the outline's lobes reaching out to the wandering edge
    {
        const float core = std::max(r - lobe, trodden.core_least);
        const float foot_a = top_under(field, a.x, a.y), foot_b = top_under(field, b.x, b.y);
        if (budget && foot_a <= ref_y + prints.under_roof && foot_b <= ref_y + prints.under_roof &&
            da_snow_depth_at(b.x, b.y) >= prints.print_depth_least)
        {
            SSnowStamp s = make_stamp(b.x, b.y, foot_b, core, trodden.sharp, Fvector2{0.f, 0.f}, 0);
            s.xz0 = a;
            s.foot_y0 = foot_a;
            s.pack = trodden.pack;
            if (da_snow_stamp_add(s))
                --budget;
        }
    }
    const u32 lobes = clampr(u32(perimeter / (lobe * trodden.lobe_step)), u32(trodden.lobes.x), u32(trodden.lobes.y));
    Fvector2 point, out;
    for (u32 i = 0; i < lobes; ++i)
    {
        const float s = (float(i) + (hash01(seed, i) - 0.5f) * trodden.lobe_shift) * perimeter / float(lobes);
        outline(s, point, out);
        const float e = edge(s) - lobe;
        trodden_print(field, point.x + out.x * e, point.y + out.y * e, ref_y, r, lobe, trodden.sharp, budget);
    }
    // Prints out past the edge: a few short trails leading off, and single steps along it.
    const u32 trails = clampr(u32(perimeter / trodden.trail_every), u32(trodden.trails.x), u32(trodden.trails.y));
    for (u32 j = 0; j < trails; ++j)
    {
        const float s0 = hash01(seed, 2000 + j) * perimeter;
        outline(s0, point, out);
        const float e = edge(s0);
        Fvector2 at{point.x + out.x * e, point.y + out.y * e};
        float heading = std::atan2(out.x, out.y) + (hash01(seed, 2100 + j) - 0.5f) * trodden.trail_turn;
        const float bend = (hash01(seed, 2200 + j) - 0.5f) * trodden.trail_bend;
        const u32 steps = trodden.trail_steps + u32(hash01(seed, 2300 + j) * float(trodden.trail_steps_more));
        for (u32 k = 0; k < steps; ++k)
        {
            heading += bend;
            const Fvector2 fw{_sin(heading), _cos(heading)};
            at.set(at.x + fw.x * trodden.stride, at.y + fw.y * trodden.stride);
            const float side = (k & 1) ? trodden.side : -trodden.side;
            trodden_print(field, at.x + fw.y * side, at.y - fw.x * side, ref_y, r + trodden.stride * float(k + 1),
                trodden.foot, 0.f, budget);
        }
    }
    const u32 steps = clampr(u32(perimeter / trodden.step_every), u32(trodden.steps.x), u32(trodden.steps.y));
    for (u32 i = 0; i < steps; ++i)
    {
        const float s = hash01(seed, 3000 + i) * perimeter;
        outline(s, point, out);
        const float e = edge(s) + trodden.step_out + hash01(seed, 3100 + i) * trodden.step_out_more;
        const float slip = (hash01(seed, 3200 + i) - 0.5f) * trodden.step_aside;
        trodden_print(field, point.x + out.x * e + out.y * slip, point.y + out.y * e - out.x * slip, ref_y, r + e,
            trodden.foot, 0.f, budget);
    }
}

// What the levels' dresses press into the snow: their fires and their trodden patches.
void dress_frame(const SSnowField& field)
{
    const Fvector2 still{0.f, 0.f};
    XmsLevelDress::ForEachTrodden([&](const XMS::LevelTrodden& t, u32 seed) { trodden_frame(field, t, seed); });
    const SnowThaw& fires = *g_snow_thaw;
    const SnowPrints& prints = *g_snow_prints;
    // A module's fire (overlay.things, `flicker = fire`) is always lit: thawed through, its pit and thaw as wide as its
    // bed is to a campfire's.
    XmsLevelDress::ForEachFire([&](const Fvector& p, float size) {
        if (!in_window(p, fires.window))
            return;
        float top = top_under(field, p.x, p.z);
        // (a fire's own wood - a teepee - stands up into its flame: the snow it thaws lies on the ground under it, not
        // on the wood; a fire on a floor or a roof stands on that)
        if (top > p.y - fires.on_wood)
            top = std::min(top, lowest_under(field, field.ground, p.x, p.z));
        const float depth = da_snow_depth_at(p.x, p.z);
        if (depth < prints.print_depth_least || p.y < top - prints.under_roof)
            return;
        const float k = size > 0.f ? size / fires.bed : 1.f;
        stamp(p.x, p.z, top, (fires.pit + fires.pit_melted) * k, fires.pit_sharp, still, 3, 1.f);
        stamp(p.x, p.z, top + depth * (1.f - fires.thawed), fires.thaw * k, fires.thaw_sharp, still, 3, 1.f);
    });
}
} // namespace

void da_snow_deform_dress()
{
    if (da_snow_field() && da_snow_frame().active)
        dress_frame(*da_snow_field());
}

float da_snow_depth_over(const Fvector& point)
{
    const SSnowField* field = da_snow_field();
    return field && da_snow_frame().active ? snow_over(*field, point).depth : 0.f;
}

void da_snow_probe(const Fvector& p)
{
    const SSnowField* f = da_snow_field();
    if (!f)
    {
        Msg("* [qa] snow probe: no field");
        return;
    }
    const int cx = clampr(iFloor((p.x - f->origin.x) / f->texel), 0, int(f->dim_x) - 1);
    const int cz = clampr(iFloor((p.z - f->origin.y) / f->texel), 0, int(f->dim_z) - 1);
    const size_t i = size_t(cz) * f->dim_x + cx;
    Msg("* [qa] snow probe at %.2f %.2f %.2f: top under %.2f, texel top %.2f ground %.2f cover %u, depth %.3f open %.3f, in snow %s, a step in %.3f of it",
        p.x, p.y, p.z, top_under(*f, p.x, p.z), f->top[i], f->ground[i], f->cover.empty() ? 0u : u32(f->cover[i]),
        da_snow_depth_at(p.x, p.z), da_snow_open_depth_at(p.x, p.z), in_snow(*f, p.x, p.z, p.y) ? "yes" : "no", snow_over(*f, p).depth);
}

void da_snow_deform_settled(CPhysicsShellHolder& object)
{
    if (!da_snow_field() || !da_snow_frame().active)
        return;
    CPhysicsShellHolder* h;
    if (!resting_candidate(&object, h, false) || !in_window(h->Position()))
        return;
    SRestPrint print;
    plan_resting(*h, print);
    // Not past the creatures' share of the frame's list, and recorded only when laid whole: otherwise the
    // next scan lays it.
    if (print.count + g_snow_prints->creature_reserve > da_snow_stamps_room() || !lay_print(print))
        return;
    g_resting[h->ID()] = {h->Position(), g_scan, ring_of(h->Position())};
}

void da_snow_deform_frame()
{
    const float now = Device.fTimeGlobal;
    const bool active = da_snow_field() && da_snow_frame().active;
    if (active)
    {
        moving_frame(*da_snow_field());
        campfires_frame(*da_snow_field());
        dress_frame(*da_snow_field());
    }
    // The snow came (a new month, a QA sweep): whatever lies in the window is stamped afresh.
    if (active && !g_was_active)
    {
        g_resting.clear();
        g_next_scan = 0.f;
    }
    g_was_active = active;
    if (!active || now < g_next_scan || !g_pGamePersistent)
        return;
    const SnowRest& rest = *g_snow_rest;
    g_next_scan = now + rest.scan;
    ++g_scan;

    static xr_vector<ISpatial*> found;
    found.clear();
    const float window = g_snow_prints->window;
    const Fvector half{window, rest.height, window};
    g_pGamePersistent->SpatialSpace.q_box(found, STYPE_COLLIDEABLE, Device.vCameraPosition, half);
    struct SPending
    {
        float d2;
        u32 ring;
        CPhysicsShellHolder* h;
    };
    static xr_vector<SPending> pending;
    pending.clear();
    const Fvector& cam = Device.vCameraPosition;
    for (ISpatial* s : found)
    {
        CPhysicsShellHolder* h;
        if (!resting_candidate(s->dcast_GameObject(), h))
            continue;
        const Fvector& p = h->Position();
        const u32 ring = ring_of(p);
        if (!ring)
            continue;
        const auto it = g_resting.find(h->ID());
        if (it != g_resting.end() && it->second.pos.similar(p, rest.moved) && ring <= it->second.ring)
        {
            it->second.scan = g_scan;
            it->second.ring = ring;
            continue;
        }
        pending.push_back({_sqr(p.x - cam.x) + _sqr(p.z - cam.z), ring, h});
    }
    // Nearest first, within the scan's share of the list; whatever does not fit waits for the next scan.
    std::sort(pending.begin(), pending.end(), [](const SPending& a, const SPending& b) { return a.d2 < b.d2; });
    const u32 room = da_snow_stamps_room(), reserve = g_snow_prints->creature_reserve;
    u32 budget = std::min(rest.scan_prints, room > reserve ? room - reserve : 0u);
    SRestPrint print;
    for (const SPending& item : pending)
    {
        plan_resting(*item.h, print);
        if (print.count > budget)
            continue;
        budget -= print.count;
        if (lay_print(print))
            g_resting[item.h->ID()] = {item.h->Position(), g_scan, item.ring};
    }
    // What left the window (or was not laid) is forgotten, so it is stamped again when it comes back.
    for (auto it = g_resting.begin(); it != g_resting.end();)
        it = it->second.scan != g_scan ? g_resting.erase(it) : std::next(it);
}

void da_snow_deform_reset()
{
    g_resting.clear();
    g_moving.clear();
    g_next_moving = 0.f;
    g_scan = 0;
    g_next_scan = 0.f;
    g_was_active = false;
    g_profiles_loaded = false;
}
