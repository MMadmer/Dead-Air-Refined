// Copyright (c) 2026 Grizzly
// Released under the MIT licence, see License.txt

#include "StdAfx.h"
#include "creature/da_ai_senses.h"
#include "creature/da_ai_npc.h"
#include "creature/da_ai_profile.h"
#include "creature/da_ai_social.h"
#include "creature/da_ai_tactics.h"

#include "creature/ai/perception/sight.h"
#include "creature/ai/perception/transparency.h"
#include "creature/ai/stalker/ai_stalker.h"
#include "creature/danger_object.h"
#include "creature/enemy_manager.h"
#include "base/Hit.h"
#include "creature/memory_manager.h"
#include "base/memory_space.h"
#include "creature/stalker_movement_manager_smart_cover.h"
#include "object/visual_memory_manager.h"
#include "item/Weapon.h"
#include "player/Actor.h"
#include "xrEngine/Environment.h"

#include <atomic>
#include <mutex>
#include "object/ai/perception/eye.h"
#include "base/ai_monster_space.h"
#include "creature/CustomMonster.h"
#include "object/Entity.h"
#include "object/entity_alive.h"
#include "object/GameObject.h"
#include "object/Level.h"
#include "creature/stalker_movement_manager_base.h"
#include "xrCDB/xr_area.h"
#include "xrCore/Tuning.h"
#include "xrEngine/env/EnvironmentFrame.h"
#include "xrEngine/env/WeatherFrame.h"
#include "xrEngine/IGame_Level.h"
#include "xrEngine/ObjectRef.h"
#include "xrEngine/xr_object_list.h"
#include "base/alife_space.h"

namespace DaAi::Sense
{
namespace
{
Config g_config;
collide::rq_results g_ray_storage;

// Near misses arrive from the bullet manager, which may run off the main thread; drained by the main thread only.
struct NearMiss
{
    Fvector point;
    Fvector direction;
    u32 time;
    u16 shooter;
    u16 victim;
};
std::mutex g_near_miss_lock;
xr_vector<NearMiss> g_near_misses;
xr_vector<NearMiss> g_near_miss_batch;
// The queue cap the bullet thread reads; written by the main thread when the config loads, the default one until then.
constexpr u32 cap_not_read = u32(-1);
std::atomic<u32> g_near_miss_cap{cap_not_read};

struct HitGuess
{
    float pitch_share;

    void Read(const Tuning::Section& in) { in(pitch_share, "hit_pitch_share"); }
};
const Tuning::Table<HitGuess> g_hit_guess{"engine_npc_hits"};
u32 g_drained_frame{u32(-1)};

float environment_light()
{
    const env::WeatherFrame& weather = env::frame().weather;
    const Fvector sun = env::frame().KeyLight().color;
    return std::max({weather.ambient.x + weather.hemi_color.x + sun.x, weather.ambient.y + weather.hemi_color.y + sun.y,
        weather.ambient.z + weather.hemi_color.z + sun.z});
}

void read(pcstr section, pcstr key, float& value) { value = READ_IF_EXISTS(pSettings, r_float, section, key, value); }
void read(pcstr section, pcstr key, u32& value) { value = READ_IF_EXISTS(pSettings, r_u32, section, key, value); }

void read(pcstr section, pcstr key, float& first, float& second)
{
    if (!pSettings->line_exist(section, key))
        return;
    float a = first, b = second;
    if (scan(pSettings->r_string(section, key), a, " ,", b) == 2)
    {
        first = a;
        second = b;
    }
}

void read(pcstr section, pcstr key, Linear& value) { read(section, key, value.e0, value.k); }

void read(pcstr section, pcstr key, std::array<float, 4>& values)
{
    if (!pSettings->line_exist(section, key))
        return;
    pcstr text = pSettings->r_string(section, key);
    if (_GetItemCount(text) != int(values.size()))
        return;
    string64 item;
    for (size_t i = 0; i < values.size(); ++i)
        values[i] = float(atof(_GetItem(text, int(i), item)));
}

// The keys of [ai_noise], of [ai_light] and of [ai_errors]; the engine keeps its own amounts of the last in two sections.
template <typename F>
void noise_keys(Config& c, F&& f)
{
    f("heard_repeat", c.heard_repeat_ms, c.heard_repeat_m);
    f("heard_repeat_far", c.heard_repeat_far_ms, c.heard_repeat_far_m);
    f("detached_m", c.detached_m);
    f("step_range", c.step_range);
    f("noise_range", c.noise_range);
    f("edge_power", c.edge_power);
    f("touch_m", c.touch_m);
    f("near_misses_max", c.near_misses_max);
    f("near_miss_ttl_ms", c.near_miss_ttl_ms);
    f("near_miss_suppression", c.near_miss_suppression);
    f("near_miss_radius", c.near_miss_radius, c.near_miss_min);
    f("suppression_decay", c.suppression_decay);
    f("near_miss_estimate_ms", c.near_miss_estimate_ms);
    f("near_miss_hit_ms", c.near_miss_hit_ms);
    f("near_miss_queue_max", c.near_miss_queue_max);
}

template <typename F>
void light_keys(Config& c, F&& f)
{
    f("opaque_below", c.opaque_below);
    f("fog_sight", c.fog_sight);
    f("ambient", c.ambient_day, c.ambient_night);
    f("night_hours", c.night_hours);
    f("flash_period_ms", c.flash_period_ms);
    f("flash_ttl_ms", c.flash_ttl_ms);
    f("flash_rays", c.flash_rays);
    f("flashes_max", c.flashes_max);
    f("muzzle_range", c.muzzle_range_day, c.muzzle_range_night);
    f("muzzle_silenced", c.muzzle_silenced);
    f("torch_range", c.torch_range_day, c.torch_range_night);
    f("torch_strength", c.torch_strength_min, c.torch_strength_max);
    f("torch_notice", c.torch_notice);
    f("torch_period_ms", c.torch_period_ms);
    f("torch_suspect_ms", c.torch_suspect_ms);
    f("torch_scan_rays", c.torch_scan_rays);
    f("torch_scan_checks", c.torch_scan_checks);
    f("spot_darkness", c.spot_darkness);
    f("spot_range", c.spot_range);
    f("spot_err_k", c.spot_err_k);
}

template <typename F>
void error_keys(Config& c, F&& f)
{
    f("heard_shot", c.heard_shot);
    f("heard_step", c.heard_step);
    f("heard_other", c.heard_other);
    f("hit_cone_deg", c.hit_cone_deg);
    f("hit_distance_err", c.hit_distance_err);
    f("near_miss_cone_deg", c.near_miss_cone_deg);
    f("near_miss_distance_prior", c.near_miss_distance_prior_min, c.near_miss_distance_prior_max);
    f("muzzle_flash", c.muzzle_flash);
    f("flashlight", c.flashlight);
}

template <typename F>
void hit_keys(Config& c, F&& f)
{
    f("heard_silenced_mult", c.heard_silenced_mult);
    f("heard_skill_base", c.heard_skill_base);
    f("hit_distance_prior", c.hit_distance_prior_min, c.hit_distance_prior_max);
}

// One key out of a section of the engine's data.
struct DefaultKey
{
    Tuning::Section in;

    void operator()(pcstr key, auto& value) const { in(value, key); }
    template <typename T>
    void operator()(pcstr key, T& first, float& second) const
    {
        Fvector2 pair{};
        in(pair, key);
        first = T(pair.x);
        second = pair.y;
    }
    void operator()(pcstr key, Linear& value) const { (*this)(key, value.e0, value.k); }
};

// The same out of a section of dead_air_x64_ai.ltx, which may be silent.
struct KeyOf
{
    pcstr section;

    void operator()(pcstr key, auto& value) const { read(section, key, value); }
    void operator()(pcstr key, float& first, float& second) const { read(section, key, first, second); }
    void operator()(pcstr key, u32& first, float& second) const
    {
        float value = float(first);
        read(section, key, value, second);
        first = u32(_max(value, 0.f));
    }
};

struct Defaults : Config
{
    void Read(const Tuning::Section& in)
    {
        noise_keys(*this, DefaultKey{in});
        light_keys(*this, DefaultKey{in.beside("engine_npc_light")});
        error_keys(*this, DefaultKey{in.beside("engine_npc_errors")});
        hit_keys(*this, DefaultKey{in.beside("engine_npc_hits")});
    }
};
const Tuning::Table<Defaults> g_defaults{"engine_npc_noise"};

void load_config()
{
    Config& c = g_config;
    c = *g_defaults;
    noise_keys(c, KeyOf{"ai_noise"});
    light_keys(c, KeyOf{"ai_light"});
    error_keys(c, KeyOf{"ai_errors"});
    hit_keys(c, KeyOf{"ai_errors"});
    c.near_misses_max = _max(c.near_misses_max, 1u);
    g_near_miss_cap = c.near_miss_queue_max;
    c.loaded = true;
}

SenseState* state_of(const CAI_Stalker& npc)
{
    const NpcState* state = npc.da_ai();
    return state && !state->dead ? state->sense : nullptr;
}

// An estimate already placed where the NPC believes it (no further random offset), on the level graph.
Estimate estimate_at(const CAI_Stalker& npc, const CGameObject* target, const Fvector& position, float err,
    Source source, float confidence)
{
    Estimate result{};
    result.pos = position;
    result.vertex = Know::resolve_vertex(result.pos, &npc.Position());
    result.err = err;
    result.t_observed = Device.dwTimeGlobal;
    result.target = target ? target->ID() : u16(-1);
    result.reporter = npc.ID();
    result.source = source;
    result.confidence = clampr(confidence, 0.f, 1.f);
    return result;
}

// What an eye would get of the light through the level.
float share_of_light(const Fvector& from, const Fvector& dir, float range)
{
    Perception::Eye::Wall wall{};
    return Perception::through_level(*Level().ObjectSpace.GetStaticModel(), from, dir, range,
        {config().opaque_below, bullet_ray}, &Perception::material_transparency, wall);
}

float current_suppression(const SenseState& state)
{
    if (state.suppression <= 0.f)
        return 0.f;
    const float elapsed = float(Device.dwTimeGlobal - state.suppression_time) / 1000.f;
    return _max(state.suppression - config().suppression_decay * elapsed, 0.f);
}

// Suppression is physical: every bullet counts at once, whatever the NPC's update schedule; only the estimate of the
// shooter waits for the NPC's own update. Runs on the main thread, once per frame.
void drain_near_misses()
{
    if (g_drained_frame == Device.dwFrame)
        return;
    g_drained_frame = Device.dwFrame;
    {
        std::lock_guard lock(g_near_miss_lock);
        if (g_near_misses.empty())
            return;
        g_near_miss_batch.swap(g_near_misses);
    }
    if (!feature(Feature::near_miss))
    {
        g_near_miss_batch.clear();
        return;
    }

    const Config& c = config();
    for (const NearMiss& miss : g_near_miss_batch)
    {
        NpcState* state = npc(miss.victim);
        if (!state || state->dead || !state->sense || !state->owner)
            continue;

        CAI_Stalker& victim = *state->owner;
        const CEntityAlive* shooter = smart_cast<const CEntityAlive*>(Level().Objects.net_Find(miss.shooter));
        if (shooter && shooter == Actor())
            Social::on_near_miss(victim);
        // A mate's line of fire is expected; fire from anyone else frightens.
        if (!shooter || victim.tfGetRelationType(shooter) == ALife::eRelationTypeFriend)
            continue;

        // Closer to the head is more frightening: the distance of the bullet line from the eyes.
        Fvector to_eye;
        to_eye.sub(victim.eye_matrix.c, miss.point);
        Fvector closest;
        closest.mad(miss.point, miss.direction, to_eye.dotproduct(miss.direction));
        const float passed = victim.eye_matrix.c.distance_to(closest);
        const float closeness = c.near_miss_radius > 0.f ?
            clampr(1.f - passed / c.near_miss_radius, c.near_miss_min, 1.f) : 1.f;

        SenseState& sense = *state->sense;
        sense.suppression = _min(current_suppression(sense) + c.near_miss_suppression * closeness, 1.f);
        sense.suppression_time = Device.dwTimeGlobal;
        stat_add(Stat::s_near_miss, 1.f, state->community);

        // One bullet of a shooter stands for the rest of them until the NPC's next update.
        const auto pending = std::find_if(sense.near_misses.begin(), sense.near_misses.end(),
            [&miss](const SenseState::NearMiss& other) { return other.who == miss.shooter; });
        if (pending != sense.near_misses.end())
            *pending = {miss.direction, miss.time, miss.shooter};
        else if (sense.near_misses.size() < c.near_misses_max)
            sense.near_misses.push_back({miss.direction, miss.time, miss.shooter});
    }
    g_near_miss_batch.clear();
}

void judge_near_miss(CAI_Stalker& npc, SenseState& state, const SenseState::NearMiss& miss)
{
    const Config& c = config();
    const u32 now = Device.dwTimeGlobal;
    const CEntityAlive* shooter = smart_cast<const CEntityAlive*>(Level().Objects.net_Find(miss.who));
    if (!shooter || now > miss.time + c.near_miss_ttl_ms || Know::sees_now(npc, shooter))
        return;
    // A bullet crossing the NPC's sphere also reports the hit it made; the hit already placed the shooter.
    if (state.hit.who == miss.who && _abs(int(miss.time) - int(state.hit.time)) <= int(c.near_miss_hit_ms))
        return;

    phmap::erase_if(state.near_miss_times,
        [now, &c](const auto& entry) { return now >= entry.second + c.near_miss_estimate_ms; });
    if (!state.near_miss_times.try_emplace(miss.who, now).second)
        return;

    // Where the crack came from: the reversed bullet direction and a guessed distance.
    const Estimate estimate = direction_guess(npc, *shooter, miss.direction, c.near_miss_cone_deg,
        c.near_miss_distance_prior_min, c.near_miss_distance_prior_max, c.hit_distance_err, Source::near_miss);
    if (estimate.source == Source::none)
        return;
    Know::observe(npc, shooter, estimate);
    Know::suspect(npc, estimate, CDangerObject::eDangerTypeAttackSound, CDangerObject::eDangerPerceiveTypeSound);
}
} // namespace

Timer::Timer(int community, bool outside_hooks)
    : m_timer(Stat::p_sense_us, community), m_community(community), m_outside_hooks(outside_hooks)
{
}

Timer::~Timer()
{
    if (m_outside_hooks)
        stat_add(Stat::p_total_us, m_timer.elapsed_us(), m_community);
}

const Config& config()
{
    if (!g_config.loaded)
        load_config();
    return g_config;
}

Fvector view_direction(const CAI_Stalker& npc)
{
    const MonsterSpace::SBoneRotation& head = npc.movement().m_head;
    Fvector view;
    view.setHP(-head.current.yaw, -head.current.pitch);
    return view;
}

bool in_view(const CAI_Stalker& npc, const Fvector& point)
{
    Fvector to;
    to.sub(point, npc.eye_matrix.c);
    const float distance = to.magnitude();
    if (distance < EPS_L)
        return true;
    to.div(distance);
    return view_direction(npc).dotproduct(to) >= _cos(deg2rad(npc.eye_fov) * .5f);
}

float darkness()
{
    const Config& c = config();
    const float brightness = environment_light();
    const float weather = c.ambient_day <= c.ambient_night ?
        (brightness < c.ambient_day ? 1.f : 0.f) :
        clampr((c.ambient_day - brightness) / (c.ambient_day - c.ambient_night), 0.f, 1.f);

    // By the clock as well: Dead Air's nights keep a bright blue sky colour (as bright as an overcast day), so the
    // weather alone left a night half dark.
    const float hour = env::frame().weather.clock / 3600.f;
    const auto [dusk, dark, dawn, light] = c.night_hours;
    float clock = 0.f;
    if (hour >= dark || hour <= dawn)
        clock = 1.f;
    else if (hour > dusk && hour < dark)
        clock = (hour - dusk) / _max(dark - dusk, EPS_L);
    else if (hour > dawn && hour < light)
        clock = (light - hour) / _max(light - dawn, EPS_L);
    return _max(weather, clock);
}

SenseState* create(CAI_Stalker& npc)
{
    config();
    return xr_new<SenseState>();
}

void destroy(SenseState* state) { xr_delete(state); }

void pre_memory(CAI_Stalker& npc, float dt)
{
    SenseState* state = state_of(npc);
    if (!state)
        return;

    Timer timer(community_of(npc), false);
    drain_near_misses();
    for (const SenseState::NearMiss& miss : state->near_misses)
        judge_near_miss(npc, *state, miss);
    state->near_misses.clear();
    judge_flashes(npc, *state);
    scan_lamps(npc, *state);
}

void on_death(CAI_Stalker& npc, IGameObject* who)
{
    if (SenseState* state = state_of(npc))
    {
        state->repeats.clear();
        state->near_misses.clear();
        state->flashes.clear();
        state->near_miss_times.clear();
        state->lamp_suspects.clear();
        state->suppression = 0.f;
    }
}

void level_unload()
{
    {
        std::lock_guard lock(g_near_miss_lock);
        g_near_misses.clear();
    }
    g_near_miss_batch.clear();
    light_level_unload();
    g_drained_frame = u32(-1);
    g_config.loaded = false;
}

bool ray_pick(const Fvector& start, const Fvector& dir, float range, collide::rq_target target,
    collide::rq_result& result, IGameObject* ignore)
{
    result.O = nullptr;
    result.range = range;
    result.element = -1;

    const collide::ray_defs ray(start, dir, range, bullet_ray | CDB::OPT_ONLYNEAREST, target);
    if (!Level().ObjectSpace.RayQuery(g_ray_storage, ray, nullptr, nullptr, nullptr, ignore))
        return false;
    result = *g_ray_storage.r_begin();
    return result.element >= 0;
}

bool los(const Fvector& from, const Fvector& to)
{
    Fvector dir;
    dir.sub(to, from);
    const float range = dir.magnitude();
    if (range < EPS_L)
        return true;
    return RayBudget::take(1) && share_of_light(from, dir.div(range), range) > 0.f;
}

float line_vis(const Fvector& from, const Fvector& to)
{
    Fvector dir;
    dir.sub(to, from);
    const float range = dir.magnitude();
    return range < EPS_L ? 1.f : share_of_light(from, dir.div(range), range);
}

float fog_sight_factor(float full_range)
{
    if (full_range <= EPS_L)
        return 1.f;
    const env::WeatherFrame& weather = env::frame().weather;
    const float sight = weather.fog_near + config().fog_sight * _max(weather.fog_far - weather.fog_near, 0.f);
    return clampr(sight / full_range, 0.f, 1.f);
}

float awareness(const CAI_Stalker& npc, const CGameObject* object)
{
    const CVisualMemoryManager& sight = npc.memory().visual();
    if (!object || sight.visible_now(object))
        return object ? 1.f : 0.f;
    const auto& glimpsed = sight.not_yet_visible_objects();
    const auto found = std::find_if(glimpsed.begin(), glimpsed.end(),
        [object](const MemorySpace::CNotYetVisibleObject& item) { return item.m_object == object; });
    return found == glimpsed.end() ? 0.f : clampr(found->m_value / _max(sight.visibility_threshold(), EPS_L), 0.f, 1.f);
}

float suppression(const CAI_Stalker& npc)
{
    const SenseState* state = state_of(npc);
    return state && feature(Feature::near_miss) ? current_suppression(*state) : 0.f;
}

Estimate make_estimate(const CAI_Stalker& npc, const CGameObject* target, const Fvector& truth, float err,
    Source source, float confidence)
{
    Estimate result = Know::realise(npc, target, truth, source, err);
    result.confidence = clampr(confidence, 0.f, 1.f);
    return result;
}

Estimate direction_guess(const CAI_Stalker& npc, const CGameObject& shooter, const Fvector& bullet_dir,
    float cone_deg, float prior_min, float prior_max, float distance_err, Source source)
{
    Fvector back = bullet_dir;
    back.invert();
    if (back.square_magnitude() < EPS_L)
        return {};
    back.normalize();

    // The distance comes from the NPC's own heard-shot belief of the shooter, else it is a guess within the prior.
    float prior = ::Random.randF(prior_min, prior_max);
    float spread = (prior_max - prior_min) * .5f;
    if (const Belief* belief = Know::belief(npc, shooter.ID());
        belief && belief->e.source == Source::heard_shot && belief->e.err > 0.f)
    {
        prior = npc.Position().distance_to(belief->e.pos);
        spread = 0.f;
    }
    const float guess = prior * (1.f + ::Random.randF(-distance_err, distance_err));
    const float cone = deg2rad(cone_deg);

    float yaw, pitch;
    back.getHP(yaw, pitch);
    back.setHP(yaw + ::Random.randF(-cone, cone), pitch + ::Random.randF(-cone, cone) * g_hit_guess->pitch_share);

    Fvector spot;
    spot.mad(npc.Position(), back, guess);
    const float err = _sqrt(_sqr(guess * _sin(cone)) + _sqr(_max(guess * distance_err, spread)));
    return estimate_at(npc, &shooter, spot, err, source, Know::confidence_of(err));
}

void on_hit(CAI_Stalker& npc, const SHit& hit)
{
    SenseState* state = state_of(npc);
    if (!state || !feature(Feature::hearing) || !hit.is_valide())
        return;
    const CEntityAlive* who = smart_cast<const CEntityAlive*>(hit.initiator());
    if (!who || who->ID() == npc.ID())
        return;

    const int community = community_of(npc);
    Timer timer(community, true);
    const Config& c = config();
    const float distance = npc.Position().distance_to(who->Position());

    Estimate estimate;
    if (Know::sees_now(npc, who))
        estimate = make_estimate(npc, who, who->Position(), 0.f, Source::hit, 1.f);
    else if (distance <= c.touch_m)
        estimate = make_estimate(npc, who, who->Position(), c.touch_m, Source::hit, 1.f);
    else if (hit.type() == ALife::eHitTypeFireWound)
    {
        // Only where the bullet came from: a direction cone and a guessed distance, never the shooter himself.
        estimate = direction_guess(npc, *who, hit.direction(), c.hit_cone_deg.at(1.f - profile(npc).hear_skill),
            c.hit_distance_prior_min, c.hit_distance_prior_max, c.hit_distance_err, Source::hit);
        if (estimate.source == Source::none)
            return;
    }
    else
        return;

    state->hit = {estimate, Device.dwFrame, Device.dwTimeGlobal, who->ID()};
    Know::observe(npc, who, estimate);
    Know::suspect(npc, estimate, CDangerObject::eDangerTypeAttacked, CDangerObject::eDangerPerceiveTypeHit);
}

void apply_hit_estimate(const CAI_Stalker& npc, MemorySpace::CHitObject& entry)
{
    const SenseState* state = state_of(npc);
    if (!state || state->hit.frame != Device.dwFrame || !entry.m_object || entry.m_object->ID() != state->hit.who)
        return;
    entry.m_object_params.m_position = state->hit.estimate.pos;
    if (state->hit.estimate.vertex != u32(-1))
        entry.m_object_params.m_level_vertex_id = state->hit.estimate.vertex;
}
} // namespace DaAi::Sense

void da_ai_sense_on_shot(CWeapon& weapon)
{
    // Shot accounting of the shooter's own lanes: knowledge counts blind shots, tactics the shot counters.
    if (CAI_Stalker* shooter = smart_cast<CAI_Stalker*>(weapon.H_Parent()); shooter && shooter->g_Alive())
    {
        DaAi::Know::on_own_shot(*shooter);
        DaAi::Tactics::on_own_shot(*shooter);
    }
    DaAi::Sense::muzzle_flash(weapon);
}

void da_ai_sense_queue_near_miss(u16 shooter, u16 victim, const Fvector& point, const Fvector& direction)
{
    using namespace DaAi::Sense;
    // Any thread: only ids and vectors go in; the main thread resolves the objects when it drains the queue.
    if (shooter == victim || shooter == u16(-1) || !_valid(point) || !_valid(direction))
        return;
    const u32 known = g_near_miss_cap;
    const u32 cap = known == cap_not_read ? g_defaults->near_miss_queue_max : known;
    std::lock_guard lock(g_near_miss_lock);
    if (g_near_misses.size() < cap)
        g_near_misses.push_back({point, direction, Device.dwTimeGlobal, shooter, victim});
}
