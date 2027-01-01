// Copyright (c) 2026 Grizzly
// Released under the MIT licence, see License.txt

#include "StdAfx.h"
#include "creature/da_ai_social.h"
#include "creature/da_ai_comms.h"
#include "creature/da_ai_knowledge.h"
#include "creature/da_ai_npc.h"
#include "creature/da_ai_profile.h"
#include "creature/da_ai_tactics.h"

#include "base/ai_space.h"
#include "base/alife_space.h"
#include "base/factions.h"
#include "base/Hit.h"
#include "base/inventory_space.h"
#include "base/stalker_decision_space.h"
#include "creature/ai/stalker/ai_stalker.h"
#include "creature/CustomMonster.h"
#include "creature/danger_manager.h"
#include "creature/danger_object.h"
#include "creature/enemy_manager.h"
#include "creature/memory_manager.h"
#include "creature/movement_manager.h"
#include "creature/sight_manager.h"
#include "creature/stalker_movement_manager_smart_cover.h"
#include "creature/stalker_planner.h"
#include "item/Inventory.h"
#include "item/inventory_item.h"
#include "item/InventoryOwner.h"
#include "item/Weapon.h"
#include "level/da_ai.h"
#include "object/CharacterPhysicsSupport.h"
#include "object/Entity.h"
#include "object/entity_alive.h"
#include "object/GameObject.h"
#include "object/PHMovementControl.h"
#include "player/Actor.h"
#include "player/WeaponPosture.h"
#include "xrAICore/Navigation/ai_object_location.h"
#include "xrAICore/Navigation/level_graph.h"
#include "xrCore/Tuning.h"
#include "xrScriptEngine/script_function.hpp"

#include <utility>

namespace DaAi::Social
{
namespace
{
constexpr float ms_per_s = 1000.f;

struct Meeting
{
    u32 alarm, company_known, fresh_shot, shoulder;
    Ivector2 look, look_gap, shoulder_gap;
    Fvector2 leave_after;
    float touching, remembered_pace;
    u32 full_company, lone_band;

    void Read(const Tuning::Section& in)
    {
        in(alarm, "alarm");
        in(company_known, "company_known");
        in(fresh_shot, "fresh_shot");
        in(look, "look");
        in(look_gap, "look_gap");
        in(shoulder, "shoulder");
        in(shoulder_gap, "shoulder_gap");
        in(leave_after, "leave_after");
        in(touching, "touching");
        in(remembered_pace, "remembered_pace");
        in(full_company, "full_company", 1);
        in(lone_band, "lone_band");
    }
};
const Tuning::Table<Meeting> g_meeting{"engine_npc_meeting"};

struct Faction
{
    float courage{};
    bool never{}, timid{};
};

// [ai_social*] of dead_air_x64_ai.ltx, read at the first use on a level.
struct Config
{
    bool loaded{}, known{};
    float near_m{}, grenade_m{}, see_m{}, behind_m{}, watch_cos{};
    float mates_m{}, strangers_m{}, guard_talk_m{}, lookback_m{}, lookback_s{};
    float narrow_m{}, trader_queue_m{}, stare_cos{};
    float remember_h{}, away_h{};
    float shot_ms{}, behind_ms{}, guards_wait_ms{};
    Span mate_delay_ms;
    u32 mates_max{}, strangers_max{}, answer_max{}, guards_come{};
    LadderRules ladder;
    FollowRules follow;
    TemperRules temper;
    xr_vector<Faction> factions; // by the place of the community
};
Config g_settings;

template <size_t N>
std::array<float, N> read_numbers(pcstr section, pcstr key)
{
    std::array<float, N> numbers{};
    const pcstr line = pSettings->r_string(section, key);
    string64 item;
    for (size_t index = 0; index < N; ++index)
        numbers[index] = float(atof(_GetItem(line, int(index), item)));
    return numbers;
}

Span read_span(pcstr section, pcstr key)
{
    const auto [lo, hi] = read_numbers<2>(section, key);
    return {lo, hi};
}

// Calls `mark` with each community of a list.
template <typename Mark>
void read_communities(pcstr section, pcstr key, Mark&& mark)
{
    const pcstr line = pSettings->r_string(section, key);
    string64 name;
    for (int index = 0, items = _GetItemCount(line); index < items; ++index)
    {
        const int community = factions().communities.find(_GetItem(line, index, name));
        if (community >= 0)
            mark(g_settings.factions[size_t(community)]);
    }
}

void load()
{
    g_settings = {};
    Config& c = g_settings;
    c.loaded = true;
    static constexpr pcstr common = "ai_social", ladder = "ai_social_ladder", follow = "ai_social_follow", nature = "ai_social_temper";
    c.known = pSettings->section_exist(common);
    if (!c.known)
        return;

    const auto number = [](pcstr section, pcstr key) { return pSettings->r_float(section, key); };
    const auto count = [](pcstr key) { return pSettings->r_u32(common, key); };
    c.near_m = number(common, "near_m");
    c.grenade_m = number(common, "grenade_m");
    c.see_m = number(common, "see_m");
    c.behind_m = number(common, "behind_m");
    c.behind_ms = number(common, "behind_ms");
    c.watch_cos = _cos(deg2rad(number(common, "watch_deg")));
    c.mates_m = number(common, "mates_m");
    c.strangers_m = number(common, "strangers_m");
    c.guard_talk_m = number(common, "guard_talk_m");
    c.guards_wait_ms = number(common, "guards_wait_ms");
    c.lookback_m = number(common, "lookback_m");
    c.lookback_s = number(common, "lookback_s");
    c.remember_h = number(common, "remember_h");
    c.away_h = number(common, "away_h");
    c.mates_max = count("mates_max");
    c.strangers_max = count("strangers_max");
    c.answer_max = count("answer_max");
    c.guards_come = count("guards_come");
    c.shot_ms = number(ladder, "shot_ms");
    c.mate_delay_ms = read_span(ladder, "mate_delay_ms");

    LadderRules& rules = c.ladder;
    rules.notice = read_span(ladder, "notice_ms");
    rules.word = number(ladder, "word_ms");
    rules.stand = number(ladder, "stand_ms");
    rules.voiceless = number(ladder, "voiceless_ms");
    rules.count = number(ladder, "count_ms");
    rules.calm = read_numbers<3>(ladder, "calm_ms");
    rules.lost = number(ladder, "lost_ms");
    rules.unwatched = number(common, "unwatched_ms");
    rules.rewatched = number(common, "rewatched_ms");
    rules.draw = number(common, "draw_ms");
    rules.yields = number(ladder, "yield_ms");
    rules.fight_lost = number(ladder, "fight_lost_ms");
    rules.fight_m = number(ladder, "fight_m");
    rules.pace = number(common, "manner_mult");
    rules.walk = rules.fight_lost;
    rules.talk = rules.lost;
    rules.warnings = pSettings->r_u32(ladder, "warnings");

    FollowRules& company = c.follow;
    company.follow_m = number(follow, "follow_m");
    company.speed_min = number(follow, "speed_min");
    company.same_way = number(follow, "same_way");
    company.behind = number(follow, "behind");
    company.crowd_m = number(follow, "crowd_m");
    company.crowd_rate = number(follow, "crowd_rate");
    company.stare_m = number(follow, "stare_m");
    company.stare_rate = number(follow, "stare_rate");
    company.glass_m = number(follow, "glass_m");
    company.glass_rate = number(follow, "glass_rate");
    company.decay = number(follow, "decay");
    company.steps = read_numbers<6>(follow, "steps_s");
    c.stare_cos = _cos(deg2rad(number(follow, "stare_deg")));
    c.narrow_m = number(follow, "narrow_m");
    c.trader_queue_m = number(follow, "trader_queue_m");

    c.temper = {number(nature, "rank"), number(nature, "mates"), number(nature, "hurt"), number(nature, "character"),
        number(nature, "backed"), number(nature, "bold_from"), number(nature, "timid_below"),
        g_meeting->full_company, g_meeting->lone_band};
    c.factions.resize(size_t(factions().communities.size()));
    for (size_t index = 0; index < c.factions.size(); ++index)
    {
        string128 key;
        xr_sprintf(key, "community_%s", factions().communities.name(int(index)).c_str());
        if (pSettings->line_exist(nature, key))
            c.factions[index].courage = number(nature, key);
    }
    read_communities(common, "never", [](Faction& faction) { faction.never = true; });
    read_communities(nature, "timid", [](Faction& faction) { faction.timid = true; });
}

const Config& config()
{
    if (!g_settings.loaded)
        load();
    return g_settings;
}

// A threatened person who has come to words and everybody who has a part in it; one at a time on a level. Who else is
// threatened meanwhile climbs his own ladder, and is the next principal if he is still on it.
struct Incident
{
    u32 serial{};
    u16 principal{nobody};
    u16 squad{nobody};
    int community{-1};
    u8 step{};
    Temper temper{};
    Cause cause{};
    u32 shot_at{};
    Fvector place{};
};
Incident g_incident;

// Everybody who has a part now, over the whole level.
struct Crowd
{
    u32 mates{}, strangers{}, guards{}, fighters{};
};
Crowd g_crowd;

// The last place where somebody was on a ladder: his neighbours of the same community know of it.
struct Alarm
{
    int community{-1};
    Fvector place{};
    u32 time{};
};
Alarm g_alarm;

xr_vector<u16> g_traders;
bool g_scene{}; // a scene holds the player's hands

struct Report
{
    u16 id{};
    Role role{};
    u8 step{}, previous{};
    Temper temper{};
    Cause cause{};
    u16 about{nobody};
};
constexpr size_t reports_max = 64;
xr_vector<Report> g_reports, g_report_batch;
u32 g_script_frame{u32(-1)};
bool g_script_failed{};

struct PostureReport
{
    posture::Value now;
    posture::Kind previous{};
    bool pending{};
};
PostureReport g_posture;

SocialState* state_of(const CAI_Stalker& npc)
{
    const NpcState* self = npc.da_ai();
    return self && !self->dead ? self->social : nullptr;
}

Faction faction_of(const CAI_Stalker& npc)
{
    const xr_vector<Faction>& all = config().factions;
    const int community = npc.da_ai()->community;
    return community >= 0 && size_t(community) < all.size() ? all[community] : Faction{};
}

bool within(const Fvector& one, const Fvector& other, float distance)
{
    return one.distance_to_sqr(other) <= _sqr(distance);
}

// Whether the player's camera looks this way at a person's chest.
// Any part of him counts: close by, his face is far above his middle.
bool looked_at(const CAI_Stalker& npc, float cosine)
{
    const Fvector& eye = Device.vCameraPosition;
    const Fvector& way = Device.vCameraDirection;
    Fvector to;
    npc.Center(to);
    const float half = to.y - npc.Position().y;
    if (const float level = _sqrt(_sqr(way.x) + _sqr(way.z)); half > 0.f && level > EPS_L)
    {
        const float far = _sqrt(_sqr(to.x - eye.x) + _sqr(to.z - eye.z));
        to.y = clampr(eye.y + way.y * far / level, to.y - half, to.y + half);
    }
    to.sub(eye);
    const float distance = to.magnitude();
    return distance < EPS_L || to.dotproduct(Device.vCameraDirection) >= cosine * distance;
}

bool armed(const CAI_Stalker& npc)
{
    if (held_weapon(npc))
        return true;
    const CInventory& inventory = npc.inventory();
    return smart_cast<const CWeapon*>(inventory.ItemFromSlot(INV_SLOT_2)) ||
        smart_cast<const CWeapon*>(inventory.ItemFromSlot(INV_SLOT_3));
}

bool friendly(const CAI_Stalker& npc, const CActor& actor)
{
    return npc.tfGetRelationType(&actor) == ALife::eRelationTypeFriend;
}

u32 mates_near(const CAI_Stalker& npc)
{
    const SquadState* squad = squad_of(npc);
    if (!squad)
        return 0;
    const float reach = config().mates_m;
    return u32(std::ranges::count_if(squad->members, [&npc, reach](u16 id) {
        const NpcState* mate = id == npc.ID() ? nullptr : DaAi::npc(id);
        return mate && !mate->dead && mate->owner && within(mate->owner->Position(), npc.Position(), reach);
    }));
}

Temper judge_temper(const CAI_Stalker& npc, const SocialState& state)
{
    const Faction faction = faction_of(npc);
    const CActor* actor = Actor();
    Nature who;
    who.faction = faction.courage;
    who.timid = faction.timid;
    who.health = clampr(npc.GetfHealth(), 0.f, 1.f);
    who.own = state.own;
    who.mates = mates_near(npc);
    who.band = std::max(npc.da_ai()->band, u8(1));
    who.armed = armed(npc);
    who.friendly = actor && friendly(npc, *actor);
    who.backed = state.role == Role::guard || (state.role == Role::mate && g_incident.temper == Temper::bold);
    return temper(who, config().temper);
}

void count_step(const CAI_Stalker& npc, const SocialState& state)
{
    const u8 step = state.ladder.step;
    if (state.role == state.told_role && step <= state.told_step)
        return;
    const int community = community_of(npc);
    if (state.fights && Step(step) == Step::fight)
        return stat_add(Stat::x_fight, 1.f, community);
    switch (state.role)
    {
    case Role::threatened:
        if (Step(step) == Step::notice)
            stat_add(Stat::x_notice, 1.f, community);
        else if (Step(step) == Step::word)
            stat_add(Stat::x_word, 1.f, community);
        else if (Step(step) == Step::stand)
            stat_add(Stat::x_stand, 1.f, community);
        break;
    case Role::guard:
        if (state.told_role != Role::guard)
            stat_add(Stat::x_guard, 1.f, community);
        break;
    case Role::followed:
        if (state.told_role != Role::followed)
            stat_add(Stat::x_follow, 1.f, community);
        break;
    default: break;
    }
}

// Several steps of one person in one frame are one step for the scripts. A step that finds no room is told by his next
// update.
void tell(const CAI_Stalker& npc, SocialState& state)
{
    const u8 step = state.ladder.step;
    const Temper temper = state.ladder.temper;
    // The words to the threatened go by the cause. A follower's changes within a step, and what he plays goes on.
    const bool same = step == state.told_step && temper == state.told_temper &&
        (state.role != Role::threatened || state.ladder.cause == state.told_cause);
    if (state.role == state.told_role && (state.role == Role::none || same))
        return;

    const auto queued = std::ranges::find(g_reports, state.id, &Report::id);
    if (queued == g_reports.end() && g_reports.size() >= reports_max)
        return;
    const u8 previous = queued == g_reports.end() ? state.told_step : queued->previous;
    const bool helps = state.role != Role::none && state.role != Role::threatened && state.role != Role::followed;
    const Report report{state.id, state.role, step, previous, temper, state.ladder.cause, helps ? state.about : nobody};
    if (queued == g_reports.end())
        g_reports.push_back(report);
    else
        *queued = report;

    count_step(npc, state);
    if (tracing())
        Msg("[ai] trace social npc=%u role=%u step=%u previous=%u temper=%u cause=%u warned=%u", state.id,
            u32(state.role), step, previous, u32(temper), u32(state.ladder.cause), state.ladder.warned);
    state.told_role = state.role;
    state.told_step = step;
    state.told_temper = temper;
    state.told_cause = state.ladder.cause;
}

// He has no part any more, whatever the reason: the one place that gives back what the lane has counted.
void leave(SocialState& state)
{
    switch (state.role)
    {
    case Role::mate: --g_crowd.mates; break;
    case Role::bystander: --g_crowd.strangers; break;
    case Role::guard: --g_crowd.guards; break;
    default: break;
    }
    if (state.fights)
        --g_crowd.fighters;
    if (g_incident.principal == state.id)
        g_incident.principal = nobody;
    state.fights = false;
    state.role = Role::none;
    state.ladder.step = 0;
    state.about = nobody;
    state.noticing = 0.f;
}

// What the ladder leaves in his memory: a word once is 1, more than words or a hit is 2.
void keep(const SocialState& state, bool was_hit)
{
    const Ladder& ladder = state.ladder;
    u8 level = u8(was_hit ? 2 : 0);
    switch (state.role)
    {
    case Role::threatened:
    case Role::mate:
    case Role::guard:
        if (ladder.highest >= u8(Step::word))
            level = std::max(level, u8(ladder.highest >= u8(Step::stand) ? 2 : 1));
        break;
    case Role::followed:
        if (ladder.highest >= u8(Follow::word))
            level = std::max(level, u8(1));
        break;
    default: break;
    }
    if (!level)
        return;
    const bool heard = ladder.warned && state.role != Role::none;
    const bool fought = state.fights || was_hit;
    const u8 flags = u8((heard ? was_warned : 0) | (fought ? has_fought : 0));
    remember(state.id, state.section_crc, level, flags, config().remember_h);
}

enum class End : u8
{
    calm, // by itself: he looks back for a while
    broken, // something else holds him now
    hit
};

void finish(CAI_Stalker& npc, SocialState& state, End how)
{
    const bool fought = state.fights;
    keep(state, how == End::hit);
    leave(state);
    npc.sight().glance(nobody, 0);
    if (const CActor* actor = Actor(); actor && fought)
        Know::forget_enemy_callback(npc, actor->ID());
    if (how == End::calm)
    {
        stat_add(Stat::x_calm, 1.f, community_of(npc));
        state.next_look = Device.dwTimeGlobal + u32(::Random.randI(g_meeting->look_gap.x, g_meeting->look_gap.y));
        state.looks_until = Device.dwTimeGlobal + u32(config().lookback_s * ms_per_s);
    }
    tell(npc, state);
}

void take(CAI_Stalker& npc, SocialState& state, const CActor& actor, Role role, u8 step, Cause cause, u16 about)
{
    leave(state);
    state.role = role;
    state.about = about;
    state.next_look = 0;
    switch (role)
    {
    case Role::mate: ++g_crowd.mates; break;
    case Role::bystander: ++g_crowd.strangers; break;
    case Role::guard: ++g_crowd.guards; break;
    default: break;
    }
    state.ladder = {};
    state.ladder.temper = judge_temper(npc, state);
    state.ladder.cause = cause;
    state.ladder.go(step);
    if (role != Role::followed)
    {
        state.company = {};
        npc.sight().glance(actor.ID(), 0);
    }
}

void begin_fight(CAI_Stalker& npc, SocialState& state, const CActor& actor)
{
    state.fights = true;
    ++g_crowd.fighters;
    Know::forget_enemy_callback(npc, actor.ID());
}

// One update of one person.
struct Now
{
    CAI_Stalker& npc;
    SocialState& state;
    CActor& actor;
    const posture::Value& weapon;
    float seconds;
    float distance;
    bool sees;
};

// What the player's weapon does to a person.
Cause threat_to(u16 id, u32 shot_at, float distance, bool sees, const posture::Value& weapon)
{
    const Config& c = config();
    if (shot_at && float(Device.dwTimeGlobal - shot_at) < c.shot_ms)
        return Cause::shot;
    if (weapon.tool == posture::Tool::grenade && sees && distance <= c.grenade_m)
        return Cause::grenade;
    if (weapon.target != id)
        return Cause::none;
    switch (weapon.kind)
    {
    case posture::Kind::muzzle: return Cause::muzzle;
    case posture::Kind::sights: return weapon.tool == posture::Tool::blade ? Cause::blade : Cause::sights;
    default: return Cause::none;
    }
}

// A shot is remembered for longer than it presses.
bool is_under_fire(u16 id, u32 shot_at, Cause threat, const posture::Value& weapon)
{
    if (threat != Cause::shot)
        return threat == Cause::sights;
    const bool lies_on_him = weapon.target == id && weapon.kind == posture::Kind::sights;
    return lies_on_him || (weapon.kind != posture::Kind::away && Device.dwTimeGlobal - shot_at < g_meeting->fresh_shot);
}

// A danger his brain acts on. The memory alone does not tell: a far shot of somebody else or a corpse he has done with
// stays selected there until a planner moves past it.
bool minds_another_danger(const Now& now)
{
    const CDangerObject* danger = now.npc.memory().danger().selected();
    const CStalkerPlanner& brain = now.npc.brain();
    if (!danger || !brain.initialized())
        return false;
    if (danger->object() == &now.actor && danger->type() != CDangerObject::eDangerTypeGrenade)
        return false;
    constexpr u32 in_danger = StalkerDecisionSpace::eWorldPropertyDanger;
    const auto* property = brain.current_state().property(in_danger);
    return property && property->condition() == in_danger && property->value();
}

// The player holds no peace with him, or something else does not leave him the time.
bool is_busy(const Now& now)
{
    const CAI_Stalker& npc = now.npc;
    if (g_scene || !now.actor.g_Alive() || npc.wounded() || faction_of(npc).never)
        return true;
    if (now.state.fights)
        return false;
    if (npc.memory().enemy().selected() || Tactics::engine_combat(npc) ||
        npc.tfGetRelationType(&now.actor) == ALife::eRelationTypeEnemy)
    {
        return true;
    }
    return minds_another_danger(now);
}

bool heard_behind(const Now& now)
{
    if (now.distance > config().behind_m)
        return false;
    const Belief* belief = Know::belief(now.npc, now.actor.ID());
    return belief && (belief->e.source == Source::heard_reload || belief->e.source == Source::heard_item) &&
        float(Device.dwTimeGlobal - belief->e.t_observed) <= config().behind_ms;
}

// Whether the weapon on him can be known to him: he sees it, has heard it behind him, his neighbour is up already.
bool is_aware(const Now& now, Cause threat)
{
    if (threat == Cause::shot || (now.sees && now.distance <= config().see_m) || heard_behind(now))
        return true;
    return g_alarm.community == now.npc.da_ai()->community && g_alarm.time &&
        Device.dwTimeGlobal - g_alarm.time < g_meeting->alarm &&
        within(g_alarm.place, now.npc.Position(), config().mates_m);
}

Climber climber_of(const Now& now)
{
    const SocialState& state = now.state;
    return {state.own, state.last_step, manner(state.id, state.section_crc), armed(now.npc), friendly(now.npc, now.actor),
        state.person == Person::trader};
}

Moment moment_of(const Now& now, Cause threat)
{
    Moment moment;
    moment.ms = now.seconds * ms_per_s;
    moment.threat = threat;
    moment.under_fire = is_under_fire(now.state.id, now.state.shot_at, threat, now.weapon);
    moment.sees = now.sees;
    // Once he has taken it in he knows of the weapon for as long as it stays on him.
    moment.aware = now.sees || threat != Cause::none || heard_behind(now);
    moment.watched = looked_at(now.npc, config().watch_cos);
    moment.talks = now.npc.IsTalking();
    moment.room = g_crowd.fighters < config().answer_max;
    moment.answered = g_crowd.guards != 0;
    return moment;
}

void call_guards(const Now& now, Cause cause)
{
    if (Comms::request(now.npc, Comms::Kind::threatened, now.actor.ID(), u32(cause)))
        stat_add(Stat::x_call, 1.f, community_of(now.npc));
}

// The weapon lies on somebody who has no ladder of a threatened one yet.
void meet_threat(const Now& now, Cause threat)
{
    SocialState& state = now.state;
    if (state.role == Role::mate)
    {
        const u8 step = std::max(state.ladder.step, u8(Step::notice));
        return take(now.npc, state, now.actor, Role::threatened, step, threat, nobody);
    }

    Moment moment = moment_of(now, threat);
    moment.aware = is_aware(now, threat);
    const Step step = notices(state.noticing, moment, climber_of(now), config().ladder);
    if (step != Step::calm)
        take(now.npc, state, now.actor, Role::threatened, u8(step), threat, nobody);
}

// He goes to somebody who has called: a guard at once, another when no guard is there after a while.
void answer_call(const Now& now)
{
    SocialState& state = now.state;
    const Config& c = config();
    const u32 waits = Device.dwTimeGlobal - state.called_at;
    const bool follower = state.call == Cause::following;
    if (float(waits) > c.ladder.walk || (!follower && g_incident.principal == nobody))
    {
        state.caller = nobody;
        return;
    }
    if (g_crowd.guards >= c.guards_come)
        return;
    if (state.person != Person::guard)
    {
        if (float(waits) < c.guards_wait_ms || g_crowd.guards)
            return;
        if (!armed(now.npc) || judge_temper(now.npc, state) == Temper::frightened)
        {
            state.caller = nobody;
            return;
        }
    }
    const u16 caller = std::exchange(state.caller, nobody);
    take(now.npc, state, now.actor, Role::guard, u8(Step::notice), state.call, caller);
}

// His part in what goes on before his eyes, given once an incident.
void join_incident(const Now& now)
{
    SocialState& state = now.state;
    const Config& c = config();
    if (g_incident.principal == nobody || g_incident.principal == state.id || state.judged == g_incident.serial ||
        state.person == Person::companion)
    {
        return;
    }
    const NpcState& self = *now.npc.da_ai();
    const Fvector& place = now.npc.Position();
    const bool mate = state.person != Person::trader &&
        (self.squad_id == g_incident.squad ||
            (self.community == g_incident.community && within(place, g_incident.place, c.mates_m)));
    if (!mate && (g_incident.step < u8(Step::stand) || !within(place, g_incident.place, c.strangers_m)))
        return;
    if (!now.sees)
    {
        const NpcState* principal = mate ? DaAi::npc(g_incident.principal) : nullptr;
        if (!principal || !Know::sees_now(now.npc, principal->owner))
            return;
    }
    state.judged = g_incident.serial;
    if (mate ? g_crowd.mates >= c.mates_max : g_crowd.strangers >= c.strangers_max)
        return;
    take(now.npc, state, now.actor, mate ? Role::mate : Role::bystander, u8(Step::notice),
        mate ? Cause::mate : g_incident.cause, g_incident.principal);
}

// The threatened one as the others find him.
void lead_incident(const Now& now, Cause threat)
{
    const SocialState& state = now.state;
    const Ladder& ladder = state.ladder;
    if (g_incident.principal == nobody && ladder.step >= u8(Step::word))
    {
        const NpcState& self = *now.npc.da_ai();
        g_incident = {.serial = g_incident.serial + 1,
            .principal = state.id,
            .squad = self.squad_id,
            .community = self.community};
    }
    if (g_incident.principal != state.id)
        return;
    g_incident.step = ladder.step;
    g_incident.temper = ladder.temper;
    g_incident.cause = threat == Cause::none ? ladder.cause : threat;
    g_incident.shot_at = state.shot_at;
    g_incident.place = now.npc.Position();
}

// The next step of whoever has a part; true: his ladder goes on.
bool climb(const Now& now, Cause threat)
{
    SocialState& state = now.state;
    Ladder& ladder = state.ladder;
    const Config& c = config();
    const Moment moment = moment_of(now, threat);
    if (state.fights)
        return fight(ladder, now.weapon.kind == posture::Kind::away, now.distance, moment, c.ladder) == Turn::goes_on;

    const Climber who = climber_of(now);
    const bool same = state.about == g_incident.principal; // the one he has come for is still threatened
    Turn turn = Turn::goes_on;
    switch (state.role)
    {
    case Role::threatened:
        turn = threatened(ladder, moment, who, c.ladder);
        if (turn == Turn::calls)
            call_guards(now, ladder.cause);
        break;
    case Role::mate:
        turn = mate(ladder, same ? g_incident.step : u8(0), moment, who, c.ladder, c.mate_delay_ms.at(state.own));
        break;
    case Role::bystander:
        turn = bystander(
            ladder, same, moment, who, Span{g_meeting->leave_after.x, g_meeting->leave_after.y}.at(state.own));
        break;
    case Role::guard:
    {
        Moment his = moment;
        const bool running = g_incident.principal != nobody;
        if (his.threat == Cause::none && running)
        {
            his.threat = threat_to(g_incident.principal, g_incident.shot_at,
                now.actor.Position().distance_to(g_incident.place), true, now.weapon);
            his.under_fire = is_under_fire(g_incident.principal, g_incident.shot_at, his.threat, now.weapon);
        }
        turn = guard(ladder, running, now.sees && now.distance <= c.guard_talk_m, his, who, c.ladder);
        break;
    }
    default: break;
    }
    if (turn != Turn::over && Step(ladder.step) == Step::fight && state.role != Role::bystander)
        begin_fight(now.npc, state, now.actor);
    return turn != Turn::over;
}

bool by_a_trader(const CAI_Stalker& npc)
{
    return std::ranges::any_of(g_traders, [&npc](u16 id) {
        const NpcState* trader = DaAi::npc(id);
        return trader && trader->owner && within(trader->owner->Position(), npc.Position(), config().trader_queue_m);
    });
}

Company company_of(const Now& now)
{
    const Config& c = config();
    const Fvector forward = now.npc.XFORM().k;
    const Fvector velocity = now.actor.character_physics_support()->movement()->GetVelocity();
    const float speed = _sqrt(_sqr(velocity.x) + _sqr(velocity.z));
    Fvector to_player;
    to_player.sub(now.actor.Position(), now.npc.Position());
    to_player.y = 0.f;
    to_player.normalize_safe();

    Company company;
    company.distance = now.distance;
    company.he_walks = now.npc.movement().speed() > c.follow.speed_min;
    company.player_walks = speed > c.follow.speed_min;
    company.behind = forward.dotproduct(to_player) < -c.follow.behind;
    company.same_way = velocity.x * forward.x + velocity.z * forward.z > c.follow.same_way * speed;
    company.stared = now.distance <= c.follow.stare_m && looked_at(now.npc, c.stare_cos);
    company.glass = now.weapon.kind == posture::Kind::glass && now.weapon.target == now.state.id;
    company.queue = now.distance <= c.follow.crowd_m && by_a_trader(now.npc);
    return company;
}

bool knows_of_company(const Now& now)
{
    if (now.sees || now.distance < g_meeting->touching)
        return true;
    const Belief* belief = Know::belief(now.npc, now.actor.ID());
    return belief && (belief->e.source == Source::seen || belief->e.source == Source::heard_step) &&
        Device.dwTimeGlobal - belief->e.t_observed <= g_meeting->company_known;
}

// Where nobody can step aside, whoever walks behind him has no other way.
bool in_a_narrow_place(const CAI_Stalker& npc)
{
    const CLevelGraph& graph = ai().level_graph();
    const u32 vertex = npc.ai_location().level_vertex_id();
    if (!graph.valid_vertex_id(vertex))
        return false;
    const Fvector place = graph.vertex_position(vertex);
    const auto closed = [&](float aside) {
        Fvector there;
        there.mad(place, npc.XFORM().i, aside);
        return !graph.valid_vertex_id(graph.check_position_in_direction(vertex, place, there));
    };
    const float half = config().narrow_m * .5f;
    return closed(half) && closed(-half);
}

void look_over_shoulder(const Now& now, bool at_once)
{
    SocialState& state = now.state;
    const u32 time = Device.dwTimeGlobal;
    if (!at_once && time < state.next_look)
        return;
    now.npc.sight().glance(now.actor.ID(), g_meeting->shoulder);
    state.next_look = time + u32(::Random.randI(g_meeting->shoulder_gap.x, g_meeting->shoulder_gap.y));
}

// Somebody who walks behind him, stands too near or stares; true: he has a part in it.
bool mind_company(const Now& now)
{
    SocialState& state = now.state;
    const Config& c = config();
    if (!state.follow || now.distance > c.near_m || now.npc.IsTalking())
    {
        state.company = {};
        return false;
    }
    const Nuisance worst = nuisance(company_of(now), c.follow);
    const float pace = worst.rate > 0.f && manner(state.id, state.section_crc) ? g_meeting->remembered_pace : 1.f;
    const u8 before = state.company.step;
    state.company.pass(now.seconds * worst.rate * pace, knows_of_company(now), last_follow(state.last_step), c.follow);
    const u8 step = state.company.step;
    if (!step)
        return false;

    if (state.role == Role::none)
    {
        if (worst.cause == Cause::following && in_a_narrow_place(now.npc))
        {
            state.company = {c.follow.steps[0] * .5f, 0};
            return false;
        }
        take(now.npc, state, now.actor, Role::followed, step, worst.cause, nobody);
        look_over_shoulder(now, true);
        return true;
    }

    Ladder& ladder = state.ladder;
    if (worst.cause != Cause::none)
        ladder.cause = worst.cause;
    if (step != before)
        ladder.go(step);
    if (step <= u8(Follow::look))
        look_over_shoulder(now, false);
    else if (step != before)
        now.npc.sight().glance(now.actor.ID(), 0);
    if (Follow(step) == Follow::answer && ladder.temper != Temper::bold && !ladder.called)
    {
        ladder.called = true;
        call_guards(now, Cause::following);
    }
    return true;
}

void look_back(const Now& now)
{
    SocialState& state = now.state;
    const u32 time = Device.dwTimeGlobal;
    if (!state.next_look || time < state.next_look)
        return;
    if (time >= state.looks_until)
    {
        state.next_look = 0;
        return;
    }
    if (now.distance <= config().lookback_m)
        now.npc.sight().glance(now.actor.ID(), u32(::Random.randI(g_meeting->look.x, g_meeting->look.y)));
    state.next_look = time + u32(::Random.randI(g_meeting->look_gap.x, g_meeting->look_gap.y));
}

bool is_free(const SocialState& state)
{
    const bool watches = state.role == Role::mate || state.role == Role::bystander;
    return state.role == Role::none || (watches && state.ladder.step <= 1);
}

void live(const Now& now, Cause threat)
{
    SocialState& state = now.state;
    if (threat == Cause::none)
        state.noticing = 0.f;
    else if (state.role != Role::threatened && state.role != Role::guard && !state.fights)
        meet_threat(now, threat);

    if (state.caller != nobody && is_free(state))
        answer_call(now);
    if (state.role == Role::none)
        join_incident(now);

    bool goes_on = true;
    if (state.role == Role::followed || (state.role == Role::none && threat == Cause::none))
        goes_on = mind_company(now) || state.role == Role::none;
    else if (state.role != Role::none)
        goes_on = climb(now, threat);
    if (!goes_on)
        return finish(now.npc, state, End::calm);

    if (state.role == Role::none)
        return look_back(now);
    if (state.role == Role::threatened)
        lead_incident(now, threat);
    if (state.role != Role::bystander && state.role != Role::followed)
        g_alarm = {now.npc.da_ai()->community, now.npc.Position(), Device.dwTimeGlobal};
    tell(now.npc, state);
}

constexpr pcstr posture_function = "dead_air_x64_ai_social.on_player_posture";
constexpr pcstr step_function = "dead_air_x64_ai_social.on_social_step";

template <typename... Args>
void call_script(CScriptFunction<void>& function, pcstr name, Args... args)
{
    if (!function.find())
        return;
    const auto failed = [name](pcstr what) {
        if (!g_script_failed)
            Msg("! [ai] %s failed (%s); further failures are not logged", name, what);
        g_script_failed = true;
    };
    try
    {
        function(std::move(args)...);
    }
    catch (luabind::error&)
    {
        failed("Lua error");
    }
    catch (std::exception& e)
    {
        failed(e.what());
    }
}
} // namespace

SocialState* create(CAI_Stalker& npc)
{
    SocialState* state = xr_new<SocialState>();
    state->id = npc.ID();
    state->section_crc = section_crc(npc);
    state->own = own_share(state->id, state->section_crc);
    return state;
}

void destroy(SocialState* state)
{
    if (!state)
        return;
    leave(*state);
    std::erase(g_traders, state->id);
    // Away from the player it fades sooner.
    if (!state->dead && config().known)
        fade(state->id, state->section_crc, config().away_h);
    xr_delete(state);
}

void update(CAI_Stalker& npc, float dt)
{
    SocialState* state = state_of(npc);
    if (!state)
        return;
    if (state->role == Role::none)
        tell(npc, *state); // the end of a ladder that found no room in the reports
    if (state->person == Person::none)
        return;
    CActor* actor = Actor();
    const Config& c = config();
    if (!feature(Feature::social) || !c.known || !actor)
    {
        if (state->role != Role::none)
            finish(npc, *state, End::broken);
        return;
    }

    const posture::Value& weapon = actor->posture().Now();
    if (state->shot_at && float(Device.dwTimeGlobal - state->shot_at) >= c.shot_ms)
        state->shot_at = 0;
    const bool looks = state->next_look && Device.dwTimeGlobal >= state->next_look;
    const bool concerned = state->role != Role::none || state->caller != nobody || state->shot_at || looks ||
        weapon.target == state->id || (g_incident.principal != nobody && within(npc.Position(), g_incident.place, c.see_m));
    const float distance = npc.Position().distance_to(actor->Position());
    if (!concerned && distance > c.near_m)
    {
        state->noticing = 0.f;
        state->company = {};
        return;
    }

    ScopedTimer timer(Stat::p_social_us, npc.da_ai()->community);
    const bool sees = Know::sees_now(npc, actor);
    const Now now{npc, *state, *actor, weapon, dt, distance, sees};
    if (!is_busy(now))
        return live(now, threat_to(state->id, state->shot_at, distance, sees, weapon));
    state->caller = nobody;
    state->company = {};
    state->noticing = 0.f;
    state->next_look = 0;
    if (state->role != Role::none)
        finish(npc, *state, End::broken);
}

void on_hit(CAI_Stalker& npc, const SHit& hit)
{
    SocialState* state = state_of(npc);
    const CActor* actor = Actor();
    if (!state || state->person == Person::none || state->fights || !actor || hit.initiator() != actor ||
        !feature(Feature::social) || !config().known)
    {
        return;
    }
    if (state->role != Role::none || npc.tfGetRelationType(actor) != ALife::eRelationTypeEnemy)
        finish(npc, *state, End::hit);
}

void on_death(CAI_Stalker& npc, IGameObject*)
{
    SocialState* state = state_of(npc);
    if (!state)
        return;
    leave(*state);
    state->dead = true;
    std::erase(g_traders, state->id);
    forget(state->id);
}

void on_message(CAI_Stalker& npc, const Comms::Message& message)
{
    SocialState* state = state_of(npc);
    const CActor* actor = Actor();
    if (!state || message.kind != Comms::Kind::threatened || !feature(Feature::social) || !actor ||
        message.target != actor->ID() || message.origin == state->id ||
        (state->person != Person::guard && state->person != Person::ordinary))
    {
        return;
    }
    const NpcState* caller = DaAi::npc(message.origin);
    const bool follower = message.extra == u32(Cause::following);
    if (!caller || (state->person == Person::ordinary && (follower || caller->community != npc.da_ai()->community)))
        return;
    state->caller = message.origin;
    state->call = follower ? Cause::following : Cause::called;
    state->called_at = Device.dwTimeGlobal;
}

void on_near_miss(CAI_Stalker& victim)
{
    if (SocialState* state = state_of(victim))
        state->shot_at = Device.dwTimeGlobal;
}

bool fights(const CAI_Stalker& npc, const CEntityAlive& who)
{
    const NpcState* self = npc.da_ai();
    return self && self->social && self->social->fights && &who == Actor();
}

void person(CAI_Stalker& npc, Person who, u8 last_step, bool follow)
{
    SocialState* state = state_of(npc);
    if (!state)
        return;
    if (state->person != who)
    {
        std::erase(g_traders, state->id);
        if (who == Person::trader)
            g_traders.push_back(state->id);
    }
    state->person = who;
    state->last_step = std::min(last_step, u8(Step::fight));
    state->follow = follow;
    if (who == Person::none && state->role != Role::none)
        finish(npc, *state, End::broken);
}

void warned(CAI_Stalker& npc)
{
    SocialState* state = state_of(npc);
    if (state && state->role != Role::none)
        state->ladder.warn();
}

Temper temper_of(const CAI_Stalker& npc)
{
    const SocialState* state = state_of(npc);
    if (!state || !config().known)
        return Temper::careful;
    return state->role == Role::none ? judge_temper(npc, *state) : state->ladder.temper;
}

void dispatch_script()
{
    if ((!g_posture.pending && g_reports.empty()) || g_script_frame == Device.dwFrame)
        return;
    g_script_frame = Device.dwFrame;

    ScopedTimer timer(Stat::p_social_us);
    static CScriptFunction<void> on_posture(posture_function);
    static CScriptFunction<void> on_step(step_function);
    if (std::exchange(g_posture.pending, false))
    {
        const posture::Value& now = g_posture.now;
        call_script(on_posture, posture_function, int(now.kind), int(now.tool), int(now.target), int(g_posture.previous));
    }
    // A step that a script brings about waits for the next frame.
    g_report_batch.swap(g_reports);
    for (const Report& report : g_report_batch)
    {
        const NpcState* self = DaAi::npc(report.id);
        if (!self || self->dead || !self->owner || self->owner->getDestroy())
            continue;
        call_script(on_step, step_function, self->owner->lua_game_object(), int(report.role), int(report.step),
            int(report.previous), int(report.temper), int(report.cause), int(report.about));
    }
    g_report_batch.clear();
    // Work of no NPC's update (p_max_us), but AI work all the same.
    stat_add(Stat::p_total_us, timer.elapsed_us());
}

void level_unload()
{
    g_incident = {};
    g_crowd = {};
    g_alarm = {};
    g_traders.clear();
    g_scene = false;
    g_reports.clear();
    g_report_batch.clear();
    g_posture = {};
    g_script_frame = u32(-1);
    g_script_failed = false;
    g_settings.loaded = false;
}
} // namespace DaAi::Social

void da_ai_on_posture(const posture::Value& now, const posture::Value& before)
{
    using namespace DaAi;
    Social::PostureReport& report = Social::g_posture;
    if (!report.pending)
        report.previous = before.kind;
    report.now = now;
    report.pending = true;
}

void da_ai_scene(bool on) { DaAi::Social::g_scene = on; }
void da_ai_update_actor() { DaAi::Social::dispatch_script(); }
