// Copyright (c) 2026 Grizzly
// Released under the MIT licence, see License.txt

#pragma once

#include "level/da_ai.h"
#include "creature/da_ai_knowledge.h"
#include "xrCDB/xr_collide_defs.h"
#include "xrCommon/xr_hash_map.h"
#include "creature/ai/perception/beliefs.h"

class CEntityAlive;

// What an NPC feels besides its eyes. The eyes and the ears are Dead Air's own (CVisualMemoryManager,
// CSoundMemoryManager): what is seen and what is loud enough to be heard is decided there, by its formulas and its
// numbers. This lane says where the NPC takes a sound or a shot to have come from, and how close the bullets pass. The
// hooks of the engine (da_ai_sense_*) are declared in da_ai.h.

class CAI_Stalker;
class CGameObject;
class CWeapon;
class IGameObject;
struct SHit;

namespace MemorySpace
{
struct CHitObject;
} // namespace MemorySpace

namespace DaAi
{
// Kinds of what is heard (Lua level.ai_noise names: step, reload, item, impact, voice).
enum class Noise : u8
{
    step,
    landing,
    reload,
    grenade_draw,
    item,
    torch_click,
    impact,
    voice,
    shot,
    explosion,
    count
};

// [ai:sense] begin state
struct SenseState
{
    // The last heard estimate of a source, reused for a repeat of the same kind from about the same spot within
    // [ai_noise] heard_repeat: a burst is one observation, not one per round.
    struct Repeat
    {
        Estimate estimate{};
        Fvector position{};
        u32 time{};
        u16 source{u16(-1)};
        Noise kind{Noise::count};
    };

    // The estimate of the hit being processed, handed to the hit memory entry of the same hit.
    struct HitNote
    {
        Estimate estimate{};
        u32 frame{u32(-1)};
        u32 time{};
        u16 who{u16(-1)};
    };

    // A bullet that passed close by waits for the NPC's own update to become an estimate of the shooter.
    struct NearMiss
    {
        Fvector direction; // of the bullet
        u32 time{};
        u16 who{u16(-1)};
    };

    // A muzzle flash in view waits for the NPC's own update and its rays.
    struct Flash
    {
        Fvector position;
        Fvector head; // the shooter's, which the flash lights
        u32 time{};
        u16 who{u16(-1)};
        bool muzzle_hidden{}; // the line to the muzzle is blocked, the head is still to try
    };

    xr_vector<Repeat> repeats;
    xr_vector<Flash> flashes;
    xr_vector<NearMiss> near_misses;
    xr_flat_hash_map<u16, u32> near_miss_times; // shooter -> the last estimate made of his bullets
    xr_flat_hash_map<u16, u32> lamp_suspects; // carrier -> the last danger his lamp was taken for
    HitNote hit;
    float suppression{};
    u32 suppression_time{};
    u32 torch_time{}; // next look for lamps
    u32 lamp_cursor{}; // where the next look for lamps goes on (the beams' spots)
    u32 facing_skip{}; // lamps facing the NPC a capped look left for the next one
};
// [ai:sense] end state

namespace Sense
{
// Tuning of the lane: [ai_noise], [ai_light] and the sources of [ai_errors] this lane produces. Read at the first use on
// a level; the compiled-in values equal the shipped ltx.
struct Linear
{
    float e0{};
    float k{};

    float at(float distance) const { return e0 + k * distance; }
};

struct Config
{
    // [ai_noise]
    u32 heard_repeat_ms{250};
    float heard_repeat_m{2.f};
    u32 heard_repeat_far_ms{1000};
    float heard_repeat_far_m{6.f};
    float detached_m{6.f};
    float step_range{36.f}; // audible radius of a scripted noise per unit of loudness: steps and landings
    float noise_range{40.f}; // the same for every other kind
    float edge_power{.08f}; // power at that radius; inverse square inside it
    float touch_m{2.5f};
    u32 near_misses_max{8};
    u32 near_miss_ttl_ms{1500};
    float near_miss_suppression{.25f};
    float near_miss_radius{1.5f};
    float near_miss_min{.3f};
    float suppression_decay{.3f};
    u32 near_miss_estimate_ms{500};
    u32 near_miss_hit_ms{300};
    u32 near_miss_queue_max{256};

    // [ai_light]
    float opaque_below{.05f};
    float fog_sight{.7f};
    float ambient_day{.6f};
    float ambient_night{.15f};
    float night_hours[4]{19.5f, 21.f, 4.5f, 6.f}; // dusk begins, full dark, dawn begins, full light
    u32 flash_period_ms{500};
    u32 flash_ttl_ms{1500};
    u32 flash_rays{2};
    u32 flashes_max{8};
    float muzzle_range_day{15.f};
    float muzzle_range_night{50.f};
    float muzzle_silenced{0.f};
    float torch_range_day{15.f};
    float torch_range_night{50.f};
    float torch_strength_min{.3f};
    float torch_strength_max{1.5f};
    float torch_notice{.15f};
    u32 torch_period_ms{500};
    u32 torch_suspect_ms{1000};
    u32 torch_scan_rays{4};
    u32 torch_scan_checks{8};
    float spot_darkness{.6f};
    float spot_range{50.f};
    float spot_err_k{.5f};

    // [ai_errors]
    Linear heard_shot{3.f, .08f};
    Linear heard_step{2.f, .12f};
    Linear heard_other{2.f, .1f};
    float heard_silenced_mult{2.f};
    float heard_skill_base{1.5f};
    Linear hit_cone_deg{5.f, 20.f};
    float hit_distance_err{.4f};
    float hit_distance_prior_min{30.f};
    float hit_distance_prior_max{60.f};
    float near_miss_cone_deg{25.f};
    float near_miss_distance_prior_min{20.f};
    float near_miss_distance_prior_max{80.f};
    Linear muzzle_flash{1.f, .02f};
    Linear flashlight{2.f, .05f};

    bool loaded{};
};

const Config& config();

// Times sense work into p_sense_us; work outside the core hooks (memory managers, vision) also into p_total_us.
class Timer
{
    ScopedTimer m_timer;
    int m_community;
    bool m_outside_hooks;

public:
    Timer(int community, bool outside_hooks);
    ~Timer();

    Timer(const Timer&) = delete;
    Timer& operator=(const Timer&) = delete;
};

SenseState* create(CAI_Stalker& npc);
void destroy(SenseState* state);
// Step 4 of the stalker update: the bullets that passed close by become estimates of the shooters.
void pre_memory(CAI_Stalker& npc, float dt);
void on_death(CAI_Stalker& npc, IGameObject* who);
void level_unload();

// A line of fire meets the back faces a bullet meets.
inline constexpr u32 bullet_ray = CDB::OPT_FULL_TEST;
// CObjectSpace::RayPick with bullet_ray.
bool ray_pick(const Fvector& start, const Fvector& dir, float range, collide::rq_target target,
    collide::rq_result& result, IGameObject* ignore);
// Whether an eye would see through the level along the line, under the ray budget: false too when the budget defers it.
bool los(const Fvector& from, const Fvector& to);
// The share of the light an eye would get along the same line, outside the budget (Lua level.ai_line_vis); 0 for less than
// [ai_light] opaque_below.
float line_vis(const Fvector& from, const Fvector& to);

// 0 in daylight .. 1 at night, from the brightness of the current weather ([ai_light] ambient_day/night).
float darkness();
// The direction the NPC's head looks; whether a point lies inside its field of view.
Fvector view_direction(const CAI_Stalker& npc);
bool in_view(const CAI_Stalker& npc, const Fvector& point);

// Muzzle flashes (da_ai_light.cpp): a shot shows its shooter to whoever faces it with a clear line.
void muzzle_flash(CWeapon& weapon);
void judge_flashes(CAI_Stalker& npc, SenseState& state);
// Lit lamps (da_ai_light.cpp): one that shines at the NPC, or the spot its beam lights at night, tells of its carrier.
void scan_lamps(CAI_Stalker& npc, SenseState& state);
void light_level_unload();

// Share of a full view distance the weather's fog leaves (the renderer's linear fog: clear to fog_near, opaque at
// fog_far; sight ends at fog_sight of the way), for whoever drives.
float fog_sight_factor(float full_range);
// 0..1: how close the object is to being noticed, by the value the eyes hold of it; 1 while it is seen.
float awareness(const CAI_Stalker& npc, const CGameObject* object);
// 0..1: bullets passing close to the NPC recently (near misses), decaying.
float suppression(const CAI_Stalker& npc);

// The visitor of the sound memory (voice decoding) runs after the hearing threshold for stalkers.
inline bool late_visitor(const CAI_Stalker* stalker) { return stalker && feature(Feature::hearing); }

struct Heard
{
    Estimate estimate{};
    bool store{}; // the sound memory entry takes the estimate
};

// The NPC keeps where it takes a sound to come from instead of the place of its source.
bool estimates_sounds(const CAI_Stalker& hearer);
// A sound the ears let through: the estimate, knowledge and counters. True = heard.estimate is valid.
bool on_heard(CAI_Stalker& hearer, const IGameObject* who, u32 sound_type, const Fvector& position, Heard& heard);
// A noise with no sound of its own (Lua level.ai_noise). Whoever would hear an engine sound of that power through his
// threshold and what stands between hears it: audible radius in silence = loudness x [ai_noise] step_range or noise_range.
void emit_noise(const Fvector& position, float loudness, Noise kind, const CGameObject* who);
bool noise_by_name(pcstr name, Noise& result);

// Hits: a direction cone and a distance guess unless the shooter is in own vision.
void on_hit(CAI_Stalker& npc, const SHit& hit);
// A direction guess of where shots came from: the reversed bullet direction within +-cone (pitch half of it), at the
// distance of the NPC's own heard-shot belief of the shooter, else a random prior, +-distance_err. Source none when
// the bullet direction is unknown.
Estimate direction_guess(const CAI_Stalker& npc, const CGameObject& shooter, const Fvector& bullet_dir,
    float cone_deg, float prior_min, float prior_max, float distance_err, Source source);
// Called by the hit memory manager right after it filled the entry of that hit.
void apply_hit_estimate(const CAI_Stalker& npc, MemorySpace::CHitObject& entry);

// An estimate of truth with the error the NPC assumes: knowledge's realisation (disk sample, level vertex, body
// centre height), with the lane's own confidence.
Estimate make_estimate(const CAI_Stalker& npc, const CGameObject* target, const Fvector& truth, float err,
    Source source, float confidence);
} // namespace Sense
} // namespace DaAi
