// Copyright (c) 2026 Grizzly
// Released under the MIT licence, see License.txt

#include "StdAfx.h"
#include "creature/da_ai_morale.h"
#include "creature/da_ai_comms.h"
#include "creature/da_ai_defaults.h"
#include "creature/da_ai_npc.h"
#include "creature/da_ai_profile.h"
#include "creature/da_ai_senses.h"

#include "creature/ai/monsters/basemonster/base_monster.h"
#include "creature/ai/monsters/creature_kind.h"
#include "creature/ai/stalker/ai_stalker.h"
#include "base/ai_space.h"
#include "alife/alife_object_registry.h"
#include "alife/alife_simulator.h"
#include "base/factions.h"
#include "creature/cover_manager.h"
#include "creature/cover_point.h"
#include "creature/danger_manager.h"
#include "creature/danger_object.h"
#include "base/detail_path_manager_space.h"
#include "creature/enemy_manager.h"
#include "object/EntityCondition.h"
#include "base/Hit.h"
#include "item/Inventory.h"
#include "creature/memory_manager.h"
#include "base/movement_manager_space.h"
#include "creature/sight_action.h"
#include "creature/sight_manager.h"
#include "creature/stalker_combat_actions.h"
#include "creature/stalker_movement_manager_smart_cover.h"
#include "creature/stalker_movement_restriction.h"
#include "object/visual_memory_manager.h"
#include "item/Weapon.h"
#include "xrAICore/Navigation/game_graph.h"
#include "xrAICore/Navigation/level_graph.h"
#include "alife/xrServer_Objects_ALife_Monsters.h"
#include "creature/ai/monsters/creature_traits.h"
#include "base/ai_monster_space.h"
#include "alife/alife_simulator_base.h"
#include "creature/cover_tree.h"
#include "creature/CustomMonster.h"
#include "level/da_ai.h"
#include "object/Entity.h"
#include "object/entity_alive.h"
#include "object/GameObject.h"
#include "item/inventory_item.h"
#include "item/InventoryOwner.h"
#include "base/memory_space.h"
#include "creature/movement_manager.h"
#include "creature/object_handler.h"
#include "base/object_manager.h"
#include "level/restricted_object.h"
#include "base/sight_manager_space.h"
#include "creature/stalker_base_action.h"
#include "creature/stalker_movement_manager_base.h"
#include "xrAICore/Navigation/ai_object_location.h"
#include "xrEngine/ObjectRef.h"
#include "base/alife_space.h"
#include "alife/xrServer_Object_Base.h"
#include "alife/xrServer_Objects_ALife.h"

using namespace MonsterSpace;

namespace DaAi::Morale
{
namespace
{
constexpr u16 no_id = u16(-1);
constexpr float reject = -flt_max;

// A stalker death, kept so that others can learn it later by seeing the body.
struct Death
{
    u16 victim;
    bool leader; // the squad's AI leader at the moment of death
    u32 time;
    Fvector position;
};

// [ai_morale], [ai_morale_weapons], [ai_morale_monsters] and [ai_modifiers]. Where a key is missing, the one of
// [engine_npc_morale], [engine_npc_morale_weapons] and [engine_npc_modifiers] holds.
struct Config
{
    bool loaded{};

    u32 update_ms{};
    u32 quiet_update_ms{};
    std::array<float, 4> levels{};
    float hysteresis{};
    float courage_middle{}; // of [engine_npc_morale] alone, and so is the next one
    float least_fitness{};
    float conf_base{};
    float ratio_k{};
    float ratio_max{};
    float courage_k{};
    float health_k{};
    float ammo_k{};
    float fear_k{};
    float loss_k{};
    float kill_k{};
    float kill_max{};
    float leader_conf{};

    float unknown_enemy_strength{};
    float monster_strength{};
    std::array<float, 4> band_strength{};
    std::array<float, size_t(ArmourClass::count)> armour_strength{};
    std::array<float, size_t(WeaponClass::count)> weapon_strength{};
    float wounded_health{};
    float wounded_strength{};
    float ally_weight{};
    float ally_radius{};
    u32 sightings_max{};
    float sighting_memory_s{};

    float threat_window_s{};
    float threat_distance_m{};
    float threat_suppression{};
    float ratio_hold_s{};
    float calm_reset_s{};
    float leader_contact_m{};
    float death_memory_s{};
    u32 death_records{};
    float enemy_death_seen_s{};
    float safe_record_s{};
    float rally_max_m{};

    float fear_courage_base{};
    std::array<float, 4> fear_band{};
    float fear_hit{};
    float fear_hit_dmg{};
    float fear_friendly_hit{};
    float fear_supp{};
    float fear_casualty{};
    float fear_report_mult{};
    float fear_close_m{};
    float fear_close_mult{};
    float fear_leader{};
    float fear_ally_death{};
    float fear_contagion{};
    float fear_mate_fallback{};
    float fear_grenade{};
    float fear_grenade_m{};
    float order_relief{};
    float fear_decay_k{};
    float cover_decay_mult{};
    float in_cover_protection{};

    float arrive_m{};
    float replan_s{};
    float orderly_step_m{};
    float orderly_min_gain_m{};
    Range orderly_hold_s{};
    float orderly_safe_m{};
    float retreat_min_enemy_m{};
    float retreat_back_angle{};
    Range scatter_angle{};
    float scatter_search_m{};
    float scatter_dist{};
    float scatter_cone{};
    float scatter_hide_s{};
    float scatter_hide_radius{};
    float scatter_respot_m{};
    float relocate_radius{};
    float relocate_tolerance_m{};
    float relocate_min_angle{};
    float relocate_min_travel_m{};
    float relocate_min_enemy_m{};
    float relocate_max_s{};
    float relocate_cooldown_s{};
    float surrender_health{};
    float surrender_cornered_m{};
    float cover_w_gain{};
    float cover_w_protect{};
    float cover_w_rally{};
    float cover_w_travel{};
    float cover_w_danger{};
    float cover_max_dy{};

    float acc_withdraw{};
    float stamina_run_s{};
    float stamina_sprint_mult{};
    float stamina_jog_mult{};
    float stamina_rest_s{};
    float stamina_walk_s{};
    float stamina_move_speed{};
    float stamina_wound_k{};
    std::array<float, size_t(ArmourClass::count)> stamina_armour{};
    float stamina_tired{};
    float stamina_exhausted{};
    float stamina_max_dt_s{};
    float help_health{};
    float help_repeat_s{};
    u32 help_max{};
    bool help_fanatic{};

    xr_vector<std::pair<CLASS_ID, float>> monsters; // by the monster's class id (the section's class key)

    std::array<float, size_t(ArmourClass::count)> armour_break{};
    std::array<float, size_t(ArmourClass::count)> armour_aggr{};
    std::array<float, size_t(ArmourClass::count)> armour_cover{};
    float wounded_break{};
    float wounded_aggr{};
    float low_ammo_aggr{};
    float fear_aggr{};
    float leader_alive_break{};
    float sworn_break{};
    std::array<float, 5> level_aggr{}; // panicked .. heroic
    float fanatic_push_aggr{};
    u8 wounded_max_level{}; // a Level
    Range leader_handover_s{};
    xr_vector<int> leader_alive; // community indices whose followers take heart from a leader in contact
    xr_vector<int> leader_handover; // community indices where the next in rank takes over
    xr_vector<std::pair<int, int>> sworn; // [ai_sworn_enemies]
};

Config g_cfg;
xr_vector<Death> g_deaths;
xr_flat_hash_map<int, int> g_alias;

void read(pcstr section, pcstr key, float& value) { value = READ_IF_EXISTS(pSettings, r_float, section, key, value); }
void read(pcstr section, pcstr key, u32& value) { value = READ_IF_EXISTS(pSettings, r_u32, section, key, value); }
void read(pcstr section, pcstr key, bool& value) { value = READ_IF_EXISTS(pSettings, r_bool, section, key, value); }

template <size_t N>
void read(pcstr section, pcstr key, std::array<float, N>& values)
{
    if (!pSettings->line_exist(section, key))
        return;
    const pcstr line = pSettings->r_string(section, key);
    const size_t items = _GetItemCount(line);
    string64 item;
    for (size_t index = 0; index < N && index < items; ++index)
        values[index] = float(atof(_GetItem(line, int(index), item)));
}

void read(pcstr section, pcstr key, Range& range)
{
    std::array<float, 2> values{range.lo, range.hi};
    read(section, key, values);
    range = {values[0], _max(values[0], values[1])};
}

// A level by name (panicked .. heroic) or by its index.
void read_level(pcstr section, pcstr key, u8& value)
{
    if (!pSettings->line_exist(section, key))
        return;
    static constexpr pcstr names[]{"panicked", "worried", "steady", "confident", "heroic"};
    const pcstr text = pSettings->r_string(section, key);
    for (u8 index = 0; index < std::size(names); ++index)
    {
        if (!xr_strcmp(text, names[index]))
        {
            value = index;
            return;
        }
    }
    value = u8(clampr(atoi(text), 0, int(std::size(names)) - 1));
}

int community_index(pcstr name) { return factions().communities.find(name); }

void read(pcstr section, pcstr key, xr_vector<int>& communities)
{
    communities.clear();
    if (!pSettings->line_exist(section, key))
        return;
    const pcstr line = pSettings->r_string(section, key);
    string64 item;
    for (int index = 0, count = _GetItemCount(line); index < count; ++index)
    {
        if (const int community = community_index(_GetItem(line, index, item)); community >= 0)
            communities.push_back(community);
    }
}

// The keys of [ai_morale].
template <typename F>
void each_morale_key(Config& c, F&& f)
{
    f("update_ms", c.update_ms);
    f("quiet_update_ms", c.quiet_update_ms);
    f("levels", c.levels);
    f("hysteresis", c.hysteresis);
    f("conf_base", c.conf_base);
    f("ratio_k", c.ratio_k);
    f("ratio_max", c.ratio_max);
    f("courage_k", c.courage_k);
    f("health_k", c.health_k);
    f("ammo_k", c.ammo_k);
    f("fear_k", c.fear_k);
    f("loss_k", c.loss_k);
    f("kill_k", c.kill_k);
    f("kill_max", c.kill_max);
    f("leader_conf", c.leader_conf);
    f("unknown_enemy_strength", c.unknown_enemy_strength);
    f("monster_strength", c.monster_strength);
    f("band_strength", c.band_strength);
    f("armour_strength", c.armour_strength);
    f("wounded_health", c.wounded_health);
    f("wounded_strength", c.wounded_strength);
    f("ally_weight", c.ally_weight);
    f("ally_radius", c.ally_radius);
    f("sightings_max", c.sightings_max);
    f("sighting_memory_s", c.sighting_memory_s);
    f("threat_window_s", c.threat_window_s);
    f("threat_distance_m", c.threat_distance_m);
    f("threat_suppression", c.threat_suppression);
    f("ratio_hold_s", c.ratio_hold_s);
    f("calm_reset_s", c.calm_reset_s);
    f("leader_contact_m", c.leader_contact_m);
    f("death_memory_s", c.death_memory_s);
    f("death_records", c.death_records);
    f("enemy_death_seen_s", c.enemy_death_seen_s);
    f("safe_record_s", c.safe_record_s);
    f("rally_max_m", c.rally_max_m);
    f("fear_courage_base", c.fear_courage_base);
    f("fear_band", c.fear_band);
    f("fear_hit", c.fear_hit);
    f("fear_hit_dmg", c.fear_hit_dmg);
    f("fear_friendly_hit", c.fear_friendly_hit);
    f("fear_supp", c.fear_supp);
    f("fear_casualty", c.fear_casualty);
    f("fear_report_mult", c.fear_report_mult);
    f("fear_close_m", c.fear_close_m);
    f("fear_close_mult", c.fear_close_mult);
    f("fear_leader", c.fear_leader);
    f("fear_ally_death", c.fear_ally_death);
    f("fear_contagion", c.fear_contagion);
    f("fear_mate_fallback", c.fear_mate_fallback);
    f("fear_grenade", c.fear_grenade);
    f("fear_grenade_m", c.fear_grenade_m);
    f("order_relief", c.order_relief);
    f("fear_decay_k", c.fear_decay_k);
    f("cover_decay_mult", c.cover_decay_mult);
    f("in_cover_protection", c.in_cover_protection);
    f("arrive_m", c.arrive_m);
    f("replan_s", c.replan_s);
    f("orderly_step_m", c.orderly_step_m);
    f("orderly_min_gain_m", c.orderly_min_gain_m);
    f("orderly_hold_s", c.orderly_hold_s);
    f("orderly_safe_m", c.orderly_safe_m);
    f("retreat_min_enemy_m", c.retreat_min_enemy_m);
    f("retreat_back_angle", c.retreat_back_angle);
    f("scatter_angle", c.scatter_angle);
    f("scatter_search_m", c.scatter_search_m);
    f("scatter_dist", c.scatter_dist);
    f("scatter_cone", c.scatter_cone);
    f("scatter_hide_s", c.scatter_hide_s);
    f("scatter_hide_radius", c.scatter_hide_radius);
    f("scatter_respot_m", c.scatter_respot_m);
    f("relocate_radius", c.relocate_radius);
    f("relocate_tolerance_m", c.relocate_tolerance_m);
    f("relocate_min_angle", c.relocate_min_angle);
    f("relocate_min_travel_m", c.relocate_min_travel_m);
    f("relocate_min_enemy_m", c.relocate_min_enemy_m);
    f("relocate_max_s", c.relocate_max_s);
    f("relocate_cooldown_s", c.relocate_cooldown_s);
    f("surrender_health", c.surrender_health);
    f("surrender_cornered_m", c.surrender_cornered_m);
    f("cover_w_gain", c.cover_w_gain);
    f("cover_w_protect", c.cover_w_protect);
    f("cover_w_rally", c.cover_w_rally);
    f("cover_w_travel", c.cover_w_travel);
    f("cover_w_danger", c.cover_w_danger);
    f("cover_max_dy", c.cover_max_dy);
    f("acc_withdraw", c.acc_withdraw);
    f("stamina_run_s", c.stamina_run_s);
    f("stamina_sprint_mult", c.stamina_sprint_mult);
    f("stamina_jog_mult", c.stamina_jog_mult);
    f("stamina_rest_s", c.stamina_rest_s);
    f("stamina_walk_s", c.stamina_walk_s);
    f("stamina_move_speed", c.stamina_move_speed);
    f("stamina_wound_k", c.stamina_wound_k);
    f("stamina_armour", c.stamina_armour);
    f("stamina_tired", c.stamina_tired);
    f("stamina_exhausted", c.stamina_exhausted);
    f("stamina_max_dt_s", c.stamina_max_dt_s);
    f("help_health", c.help_health);
    f("help_repeat_s", c.help_repeat_s);
    f("help_max", c.help_max);
    f("help_fanatic", c.help_fanatic);
}

// The keys of [ai_modifiers] that hold an amount.
template <typename F>
void each_modifier_key(Config& c, F&& f)
{
    f("armour_break", c.armour_break);
    f("armour_aggr", c.armour_aggr);
    f("armour_cover", c.armour_cover);
    f("wounded_break", c.wounded_break);
    f("wounded_aggr", c.wounded_aggr);
    f("low_ammo_aggr", c.low_ammo_aggr);
    f("fear_aggr", c.fear_aggr);
    f("leader_alive_break", c.leader_alive_break);
    f("sworn_break", c.sworn_break);
    f("level_aggr", c.level_aggr);
    f("fanatic_push_aggr", c.fanatic_push_aggr);
    f("leader_handover_s", c.leader_handover_s);
}

// What holds where those sections are silent.
struct Defaults : Config
{
    void Read(const Tuning::Section& in)
    {
        each_morale_key(*this, [&](pcstr key, auto& value) { read_default(in, key, value); });
        in(courage_middle, "courage_middle");
        in(least_fitness, "least_fitness", .001f);

        const Tuning::Section weapons = in.beside("engine_npc_morale_weapons");
        for (size_t index = 0; index < weapon_strength.size(); ++index)
            weapons(weapon_strength[index], weapon_class_name(WeaponClass(index)));

        const Tuning::Section modifiers = in.beside("engine_npc_modifiers");
        each_modifier_key(*this, [&](pcstr key, auto& value) { read_default(modifiers, key, value); });
        u32 level{};
        modifiers(level, "wounded_max_level", 0, u32(level_aggr.size() - 1));
        wounded_max_level = u8(level);
    }
};
const Tuning::Table<Defaults> g_defaults{"engine_npc_morale"};

void load_config()
{
    Config& c = g_cfg;
    c = *g_defaults;
    c.loaded = true;

    constexpr pcstr m = "ai_morale";
    if (pSettings->section_exist(m))
        each_morale_key(c, [&](pcstr key, auto& value) { read(m, key, value); });
    else
        Msg("! [ai] section [%s] is missing, morale goes by [engine_npc_morale]", m);

    constexpr pcstr weapons = "ai_morale_weapons";
    for (size_t index = 0; index < size_t(WeaponClass::count); ++index)
        read(weapons, weapon_class_name(WeaponClass(index)), c.weapon_strength[index]);

    constexpr pcstr monsters = "ai_morale_monsters";
    if (pSettings->section_exist(monsters))
    {
        for (const auto& item : pSettings->r_section(monsters).Data)
        {
            if (item.first.size() && item.first.size() <= 8 && item.second.size())
                c.monsters.emplace_back(TEXT2CLSID(item.first.c_str()), float(atof(item.second.c_str())));
        }
    }

    constexpr pcstr mods = "ai_modifiers";
    each_modifier_key(c, [&](pcstr key, auto& value) { read(mods, key, value); });
    read_level(mods, "wounded_max_level", c.wounded_max_level);
    read(mods, "leader_alive", c.leader_alive);
    read(mods, "leader_handover", c.leader_handover);

    // Shared with the search lane: "<community> = <community>, ..." pairs, symmetric.
    constexpr pcstr sworn = "ai_sworn_enemies";
    if (pSettings->section_exist(sworn))
    {
        string64 item;
        for (const auto& line : pSettings->r_section(sworn).Data)
        {
            const int a = line.first.size() ? community_index(line.first.c_str()) : -1;
            if (a < 0 || !line.second.size())
                continue;
            for (int index = 0, count = _GetItemCount(line.second.c_str()); index < count; ++index)
            {
                if (const int b = community_index(_GetItem(line.second.c_str(), index, item)); b >= 0)
                    c.sworn.emplace_back(a, b);
            }
        }
    }
}

const Config& cfg()
{
    if (!g_cfg.loaded)
        load_config();
    return g_cfg;
}

u32 now() { return Device.dwTimeGlobal; }
u32 ms(float seconds) { return u32(_max(0.f, seconds) * 1000.f); }
float random(const Range& range) { return ::Random.randF(range.lo, range.hi); }
size_t band_index(u8 band) { return size_t(clampr<int>(band, 1, 4) - 1); }

// A mod's community (renegade) behaves like the one [ai_community_alias] names (bandit).
int base_community(int index)
{
    if (index < 0)
        return index;
    if (const auto found = g_alias.find(index); found != g_alias.end())
        return found->second;

    int result = index;
    const shared_str name = factions().communities.name(index);
    constexpr pcstr aliases = "ai_community_alias";
    if (name.size() && pSettings->line_exist(aliases, name.c_str()))
    {
        if (const int alias = community_index(pSettings->r_string(aliases, name.c_str())); alias >= 0)
            result = alias;
    }
    g_alias.emplace(index, result);
    return result;
}

bool listed(const xr_vector<int>& communities, int community)
{
    return std::find(communities.begin(), communities.end(), base_community(community)) != communities.end();
}

MoraleState* state_of(const CAI_Stalker& npc)
{
    const NpcState* state = DaAi::npc(npc);
    return state ? state->morale : nullptr;
}

MoraleState* active_state(const CAI_Stalker& npc) { return feature(Feature::morale) ? state_of(npc) : nullptr; }

Fvector flat_direction(const Fvector& from, const Fvector& to)
{
    Fvector result = Fvector().sub(to, from);
    result.y = 0.f;
    return result.normalize_safe();
}

Fvector rotate_y(const Fvector& direction, float angle)
{
    const float c = _cos(angle), s = _sin(angle);
    return Fvector().set(direction.x * c - direction.z * s, 0.f, direction.x * s + direction.z * c);
}

// How well a level vertex hides someone from a threat position: 0 open .. 1 covered (the engine's cover data).
float protection(u32 vertex, const Fvector& from, const Fvector& threat)
{
    if (!ai().level_graph().valid_vertex_id(vertex))
        return 0.f;
    Fvector direction = Fvector().sub(threat, from);
    float yaw, pitch;
    direction.getHP(yaw, pitch);
    yaw = angle_normalize(yaw);
    const CLevelGraph& graph = ai().level_graph();
    return 1.f - _min(graph.high_cover_in_direction(yaw, vertex), graph.low_cover_in_direction(yaw, vertex));
}

// ---------------------------------------------------------------------------------------------------------------
// strength, as a person can tell it from the look of someone
// ---------------------------------------------------------------------------------------------------------------

float weapon_strength(const CInventoryItem* item)
{
    const auto* weapon = smart_cast<const CWeapon*>(item);
    return g_cfg.weapon_strength[size_t(weapon ? weapon_class(*item) : WeaponClass::none)];
}

// What one sees of another's weapon: never that NPC's weapon choice, which runs Lua and moves its throttle.
const CInventoryItem* visible_weapon(const CEntityAlive& who)
{
    if (const auto* stalker = smart_cast<const CAI_Stalker*>(&who))
        return held_weapon(*stalker);
    if (const auto* owner = smart_cast<const CInventoryOwner*>(&who))
        return owner->inventory().ActiveItem();
    return nullptr;
}

float wound_factor(const CEntityAlive& who)
{
    return who.conditions().GetHealth() < g_cfg.wounded_health ? g_cfg.wounded_strength : 1.f;
}

float human_strength(const CEntityAlive& who, const CInventoryItem* weapon)
{
    return g_cfg.armour_strength[size_t(armour_class(who))] * weapon_strength(weapon) * wound_factor(who);
}

float enemy_strength(const CEntityAlive& enemy)
{
    if (smart_cast<const CInventoryOwner*>(&enemy))
        return human_strength(enemy, visible_weapon(enemy));

    if (const CBaseMonster* const monster = smart_cast<const CBaseMonster*>(&enemy))
    {
        if (const std::optional<float>& own = monster->kind().traits.strength)
            return *own * wound_factor(enemy);
    }

    float result = g_cfg.monster_strength;
    for (const auto& [monster_class, strength] : g_cfg.monsters)
    {
        if (monster_class == enemy.CLS_ID)
        {
            result = strength;
            break;
        }
    }
    return result * wound_factor(enemy);
}

// A mate's rank is known to his squad, unlike an enemy's.
float mate_strength(const CAI_Stalker& mate, u8 band)
{
    return g_cfg.band_strength[band_index(band)] * human_strength(mate, held_weapon(mate));
}

// ---------------------------------------------------------------------------------------------------------------
// roster, deaths, leadership
// ---------------------------------------------------------------------------------------------------------------

template <typename State>
auto find_mate(State& s, u16 id)
{
    const auto found = std::find_if(s.mates.begin(), s.mates.end(), [id](const auto& mate) { return mate.id == id; });
    return found == s.mates.end() ? nullptr : &*found;
}

bool knows_death(const MoraleState& s, u16 id)
{
    return std::find(s.known_deaths.begin(), s.known_deaths.end(), id) != s.known_deaths.end();
}

const Death* recorded_death(u16 id)
{
    const auto found = std::find_if(g_deaths.begin(), g_deaths.end(), [id](const Death& d) { return d.victim == id; });
    return found == g_deaths.end() ? nullptr : &*found;
}

void expire_deaths()
{
    const u32 t = now();
    const u32 memory = ms(g_cfg.death_memory_s);
    const auto expired = [&](const Death& death) { return t > death.time + memory; };
    g_deaths.erase(std::remove_if(g_deaths.begin(), g_deaths.end(), expired), g_deaths.end());
}

void add_fear(MoraleState& s, float amount) { s.fear = clampr(s.fear + amount, 0.f, 1.f); }

float fear_sensitivity(const Profile& p, u8 band)
{
    return p.fanatic ? 0.f : _max(0.f, g_cfg.fear_courage_base - p.courage) * g_cfg.fear_band[band_index(band)];
}

// Mates who left the squad alive (another squad, offline) are dropped; the dead stay until the NPC learns of it.
void sync_mates(const CAI_Stalker& npc, MoraleState& s, const SquadState* squad)
{
    const auto in_squad = [squad](u16 id) {
        return squad && std::find(squad->members.begin(), squad->members.end(), id) != squad->members.end();
    };
    s.mates.erase(std::remove_if(s.mates.begin(), s.mates.end(),
                      [&](const MoraleState::Mate& mate) { return !in_squad(mate.id) && !recorded_death(mate.id); }),
        s.mates.end());

    s.known_deaths.erase(std::remove_if(s.known_deaths.begin(), s.known_deaths.end(),
                             [](u16 id) { return !recorded_death(id); }),
        s.known_deaths.end());

    if (!squad)
        return;
    for (const u16 id : squad->members)
    {
        if (id == npc.ID() || find_mate(s, id) || knows_death(s, id))
            continue;
        const NpcState* mate = DaAi::npc(id);
        if (mate && mate->owner && !mate->dead)
            s.mates.push_back({id, mate_strength(*mate->owner, mate->band)});
    }
}

// The believed leader follows the squad's AI leader, except that a dead leader stays the believed one until his
// death is learned, and after that the squad is leaderless until the handover (or the next calm).
void sync_leader(MoraleState& s, const SquadState* squad)
{
    const u16 current = squad ? squad->leader : no_id;
    if (s.handover_at && now() >= s.handover_at)
    {
        s.handover_at = 0;
        s.leader = current;
        return;
    }
    if (s.leader_dead || s.leader == current)
        return;
    if (s.leader != no_id && recorded_death(s.leader))
        return;
    s.leader = current;
}

bool leader_in_contact(const CAI_Stalker& npc, const MoraleState& s)
{
    if (s.leader == no_id || s.leader == npc.ID() || !find_mate(s, s.leader))
        return false;
    const NpcState* leader = DaAi::npc(s.leader);
    const NpcState* self = DaAi::npc(npc);
    if (!leader || !leader->owner || !self)
        return false;
    if (self->has_radio && leader->has_radio)
        return true;
    return Know::sees_now(npc, leader->owner) ||
        npc.Position().distance_to(leader->owner->Position()) <= g_cfg.leader_contact_m;
}

void reset_engagement(MoraleState& s)
{
    s.baseline = u8(_min<size_t>(255, 1 + s.mates.size()));
    s.losses = 0;
    s.enemy_kills = 0;
    s.low_ratio_since = 0;
    s.leader_dead = false;
    s.handover_at = 0;
}

void learn_death(CAI_Stalker& npc, MoraleState& s, u16 victim, bool was_leader, Source source, const Fvector* where)
{
    if (victim == npc.ID() || knows_death(s, victim))
        return;
    s.known_deaths.push_back(victim);
    s.quiet = false;

    const auto* mate = find_mate(s, victim);
    if (!mate)
        return;
    s.mates.erase(s.mates.begin() + (mate - s.mates.data()));

    const NpcState* self = DaAi::npc(npc);
    const Profile& p = profile(npc);
    const float sensitivity = fear_sensitivity(p, self->band);
    const bool reported = source >= Source::report_voice && source <= Source::report_hq;
    const bool close = where && npc.Position().distance_to(*where) <= g_cfg.fear_close_m;
    const float impact = (reported ? g_cfg.fear_report_mult : 1.f) * (close ? g_cfg.fear_close_mult : 1.f);

    s.losses = u8(_min(255, s.losses + 1));
    s.last_threat = now();
    add_fear(s, g_cfg.fear_casualty * sensitivity * impact);
    stat_add(Stat::m_casualty_known, 1.f, self->community);

    if (victim != s.leader && !was_leader)
        return;
    s.leader = no_id;
    s.leader_dead = true;
    s.handover_at = listed(g_cfg.leader_handover, self->community) ? now() + ms(random(g_cfg.leader_handover_s)) : 0;
    add_fear(s, g_cfg.fear_leader * sensitivity * (reported ? g_cfg.fear_report_mult : 1.f));
    stat_add(Stat::m_leader_known, 1.f, self->community);
}

// Deaths the NPC sees: a mate's (at the moment or his body later), a fresh enemy or ally death in view.
void perceive_deaths(CAI_Stalker& npc, MoraleState& s, float sensitivity, bool engaged)
{
    const u32 t = now();
    const u32 fresh = ms(g_cfg.enemy_death_seen_s);
    for (const Death& death : g_deaths)
    {
        if (death.victim == npc.ID() || knows_death(s, death.victim))
            continue;
        const bool mate = find_mate(s, death.victim);
        if (!mate && t > death.time + fresh)
            continue;
        const NpcState* victim = DaAi::npc(death.victim);
        if (!victim || !victim->owner || !Know::sees_now(npc, victim->owner))
            continue;
        if (mate)
        {
            learn_death(npc, s, death.victim, death.leader, Source::seen, &death.position);
            continue;
        }

        s.known_deaths.push_back(death.victim);
        switch (npc.tfGetRelationType(victim->owner))
        {
        case ALife::eRelationTypeEnemy:
        case ALife::eRelationTypeWorstEnemy:
            if (engaged)
                s.enemy_kills = u8(_min(255, s.enemy_kills + 1));
            break;
        case ALife::eRelationTypeFriend:
            if (npc.Position().distance_to(death.position) <= g_cfg.ally_radius)
            {
                const bool close = npc.Position().distance_to(death.position) <= g_cfg.fear_close_m;
                add_fear(s, g_cfg.fear_ally_death * sensitivity * (close ? g_cfg.fear_close_mult : 1.f));
            }
            break;
        default: break;
        }
    }
}

void sample_enemy(MoraleState& s, u16 id, float strength, u32 t)
{
    for (auto& sighting : s.sightings)
    {
        if (sighting.id == id)
        {
            sighting.strength = strength;
            sighting.time = t;
            return;
        }
    }
    if (!s.sightings.empty() && s.sightings.size() >= g_cfg.sightings_max)
    {
        s.sightings.erase(std::min_element(s.sightings.begin(), s.sightings.end(),
            [](const auto& a, const auto& b) { return a.time < b.time; }));
    }
    s.sightings.push_back({id, strength, t});
}

const MoraleState::Sighting* sighting_of(const MoraleState& s, u16 id)
{
    const auto found =
        std::find_if(s.sightings.begin(), s.sightings.end(), [id](const auto& sighting) { return sighting.id == id; });
    return found == s.sightings.end() ? nullptr : &*found;
}

// ---------------------------------------------------------------------------------------------------------------
// levels and breaking
// ---------------------------------------------------------------------------------------------------------------

Level level_of(float confidence, u8 current)
{
    const int top = int(Level::heroic);
    int result = 0;
    while (result < top && confidence >= g_cfg.levels[result])
        ++result;

    const int previous = _min(int(current), top);
    if (result > previous)
    {
        while (result > previous && confidence < g_cfg.levels[result - 1] + g_cfg.hysteresis)
            --result;
    }
    else if (result < previous)
    {
        while (result < previous && confidence >= g_cfg.levels[result] - g_cfg.hysteresis)
            ++result;
    }
    return Level(result);
}

// Shift of the break thresholds in fractions of the squad: positive = holds longer.
float break_shift(const CAI_Stalker& npc, const MoraleState& s, const Profile& p, const CEntityAlive& enemy,
    bool leader_contact, int community)
{
    float shift = g_cfg.armour_break[s.armour] + (s.wounded ? g_cfg.wounded_break : 0.f) +
        (s.leader_dead ? p.leader_dead : 0.f);
    if (leader_contact && listed(g_cfg.leader_alive, community))
        shift += g_cfg.leader_alive_break;
    if (sworn_enemy(npc, enemy))
        shift += g_cfg.sworn_break;
    return shift;
}

void clear_plan(MoraleState& s)
{
    s.cover = nullptr;
    s.target_vertex = u32(-1);
    s.hold_until = 0;
    s.replan_at = 0;
    s.hidden_since = 0;
    s.scatter_dir.set(0.f, 0.f, 0.f);
    s.arrived = false;
}

void end_episode(MoraleState& s)
{
    s.broken = false;
    s.style = Style::none;
    clear_plan(s);
}

bool try_surrender(CAI_Stalker& npc, MoraleState& s, const Profile& p, const CEntityAlive& enemy, bool cornered)
{
    // Nobody hands himself over to a mutant; a fanatic never does.
    if (s.surrender_rolled || p.surrender <= 0.f || p.fanatic || !smart_cast<const CInventoryOwner*>(&enemy))
        return false;
    if (!cornered && npc.conditions().GetHealth() >= g_cfg.surrender_health)
        return false;

    s.surrender_rolled = true;
    if (::Random.randF() >= p.surrender)
        return false;

    s.style = Style::surrender;
    s.counted = false;
    clear_plan(s);
    Comms::request(npc, Comms::Kind::surrender, enemy.ID(), 0);
    return true;
}

Style style_of(RoutStyle rout)
{
    switch (rout)
    {
    case RoutStyle::orderly: return Style::orderly;
    case RoutStyle::scatter: return Style::scatter;
    case RoutStyle::relocate: return Style::relocate;
    default: return Style::none;
    }
}

void begin_break(CAI_Stalker& npc, MoraleState& s, const Profile& p, const CEntityAlive& enemy, bool ordered)
{
    s.style = style_of(p.rout_style);
    if (s.style == Style::none)
        return;

    s.broken = true;
    s.break_time = now();
    s.counted = false;
    s.surrender_rolled = false;
    clear_plan(s);
    // A fanatic's relocation is no panic.
    if (s.style != Style::relocate)
        stat_add(Stat::m_panicked, 1.f, DaAi::npc(npc)->community);

    const bool cornered =
        Know::sees_now(npc, &enemy) && Know::known_distance(npc, enemy) <= g_cfg.surrender_cornered_m;
    if (try_surrender(npc, s, p, enemy, cornered))
        return;
    // An order to fall back is not repeated by everyone who obeys it.
    if (s.style == Style::orderly && !ordered)
        Comms::request(npc, Comms::Kind::fall_back, enemy.ID(), 0);
}

void finish_relocation(MoraleState& s)
{
    end_episode(s);
    s.cooldown_until = now() + ms(g_cfg.relocate_cooldown_s);
    reset_engagement(s);
}

// ---------------------------------------------------------------------------------------------------------------
// fatigue and wounds
// ---------------------------------------------------------------------------------------------------------------

// Running drains the profile's sprint budget (its stamina is the fitness: a fit man runs longer and gets his breath
// back sooner), faster in a panic sprint, in heavy armour and when hurt; walking and rest restore it.
void update_stamina(CAI_Stalker& npc, MoraleState& s, const Profile& p, float elapsed, float health)
{
    const float dt = _min(elapsed, g_cfg.stamina_max_dt_s);
    if (dt <= 0.f)
        return;

    const auto& movement = npc.movement();
    const float fitness = _max(g_cfg.least_fitness, p.stamina);
    const bool moving = movement.speed() > g_cfg.stamina_move_speed;
    float gait = 0.f;
    if (moving && movement.movement_type() == eMovementTypeRun)
    {
        switch (movement.mental_state())
        {
        case eMentalStatePanic: gait = g_cfg.stamina_sprint_mult; break;
        case eMentalStateFree: gait = g_cfg.stamina_jog_mult; break;
        default: gait = 1.f; break;
        }
    }

    if (gait > 0.f)
    {
        const float wounds = 1.f + g_cfg.stamina_wound_k * (1.f - clampr(health, 0.f, 1.f));
        const float drain = gait * g_cfg.stamina_armour[s.armour] * wounds / (_max(1.f, g_cfg.stamina_run_s) * fitness);
        s.stamina = _max(0.f, s.stamina - drain * dt);
    }
    else
    {
        const float recover_s = _max(1.f, moving ? g_cfg.stamina_walk_s : g_cfg.stamina_rest_s);
        s.stamina = _min(1.f, s.stamina + fitness / recover_s * dt);
    }

    if (s.stamina <= g_cfg.stamina_exhausted)
        s.winded = true;
    else if (s.stamina >= g_cfg.stamina_tired)
        s.winded = false;
}

// A badly hurt NPC calls for help while someone who could come is believed near: aloud while it still fights, a
// weak call from the ground once the script's wounded scheme laid it down. Repeated after help_repeat_s, at most
// help_max times, and anew when it goes down. The words carry where it lies (comms: payload = its own position).
void call_for_help(CAI_Stalker& npc, MoraleState& s, const Profile& p, float health, bool threatened)
{
    // A fanatic bears it in silence, as DA's own wounded scheme has it ([ai_morale] help_fanatic).
    if (p.fanatic && !g_cfg.help_fanatic)
        return;
    const bool down = npc.wounded();
    if (!down && health >= g_cfg.help_health)
    {
        s.help_calls = 0;
        s.down = false;
        return;
    }

    const bool fell = down && !s.down;
    s.down = down;
    if ((s.broken && s.style == Style::surrender) || (s.mates.empty() && !s.allies) || (!down && !threatened))
        return;
    if (!fell && (s.help_calls >= g_cfg.help_max || (s.help_time && now() < s.help_time + ms(g_cfg.help_repeat_s))))
        return;
    if (!Comms::request(npc, Comms::Kind::help, npc.ID(), 0, down ? Comms::quiet : 0))
        return;

    s.help_time = now();
    s.help_calls = u8(_min(255, s.help_calls + 1));
    stat_add(Stat::m_help_shout, 1.f, DaAi::npc(npc)->community);
}

// ---------------------------------------------------------------------------------------------------------------
// retreat: covers and movement
// ---------------------------------------------------------------------------------------------------------------

// The best scored cover within the radius; the score returns `reject` for covers the style must not use. The chosen
// cover is registered with the agent manager like the stock cover searches do.
template <typename Score>
const CCoverPoint* choose_cover(CAI_Stalker& npc, float radius, Score&& score)
{
    const Fvector& position = npc.Position();
    CStalkerMovementRestrictor restrictor(&npc, false);
    const CCoverPoint* best = nullptr;
    float best_value = reject;
    ai().cover_manager().covers().nearest(position, radius, [&](const CCoverTree::Cover& found) {
        const CCoverPoint* const cover = found.point;
        if (cover->m_is_smart_cover || position.distance_to_sqr(found.position) > _sqr(radius) ||
            _abs(position.y - found.position.y) > g_cfg.cover_max_dy)
        {
            return;
        }
        if (!npc.movement().restrictions().accessible(found.position) || !restrictor(cover))
            return;
        float value = score(*cover);
        if (value == reject)
            return;
        value -= g_cfg.cover_w_danger * (1.f - restrictor.weight(cover));
        if (value > best_value)
        {
            best = cover;
            best_value = value;
        }
    });
    restrictor.finalize(best);
    return best;
}

// The farthest reachable vertex in a straight line, like the script's vertex_in_direction.
u32 vertex_toward(CAI_Stalker& npc, const Fvector& direction, float distance)
{
    const u32 start = npc.ai_location().level_vertex_id();
    const CLevelGraph& graph = ai().level_graph();
    if (!graph.valid_vertex_id(start) || !npc.movement().restrictions().accessible(start))
        return u32(-1);

    const Fvector from = graph.vertex_position(start);
    const Fvector to = Fvector().mad(from, direction, distance);
    u32 result = u32(-1);
    npc.movement().restrictions().add_border(start, distance);
    graph.farthest_vertex_in_direction(start, from, to, result, nullptr, true);
    npc.movement().restrictions().remove_border();
    if (!graph.valid_vertex_id(result) || result == start || !npc.movement().restrictions().accessible(result))
        return u32(-1);
    return result;
}

bool has_target(const MoraleState& s) { return ai().level_graph().valid_vertex_id(s.target_vertex); }

void set_target(MoraleState& s, const CCoverPoint& cover)
{
    s.cover = &cover;
    s.target = cover.position();
    s.target_vertex = cover.level_vertex_id();
    s.arrived = false;
}

void set_target(MoraleState& s, u32 vertex)
{
    s.cover = nullptr;
    s.target = ai().level_graph().vertex_position(vertex);
    s.target_vertex = vertex;
    s.arrived = false;
}

// A tired man no longer sprints; a winded one walks until he has his breath back.
void move(CAI_Stalker& npc, const MoraleState& s, EMovementType type, EMentalState mental)
{
    if (mental == eMentalStatePanic && s.stamina < g_cfg.stamina_tired)
        mental = eMentalStateDanger;
    if (s.winded)
    {
        type = eMovementTypeWalk;
        mental = eMentalStateDanger;
    }

    auto& movement = npc.movement();
    movement.set_desired_direction(nullptr);
    movement.set_path_type(MovementManager::ePathTypeLevelPath);
    movement.set_detail_path_type(DetailPathManager::eDetailPathTypeSmooth);
    movement.set_level_dest_vertex(s.target_vertex);
    movement.set_desired_position(&s.target);
    movement.set_body_state(eBodyStateStand);
    movement.set_movement_type(type);
    movement.set_mental_state(mental);
}

void stay(CAI_Stalker& npc, EBodyState body, EMentalState mental)
{
    auto& movement = npc.movement();
    movement.set_desired_direction(nullptr);
    movement.set_path_type(MovementManager::ePathTypeLevelPath);
    movement.set_detail_path_type(DetailPathManager::eDetailPathTypeSmooth);
    movement.set_nearest_accessible_position();
    movement.set_movement_type(eMovementTypeStand);
    // The movement manager throws on a crouch with a free mind, from either side: a crouch takes the mind first, a
    // free mind takes the standing body first (the NPC may come from a calm action).
    if (body == eBodyStateCrouch)
    {
        movement.set_mental_state(mental);
        movement.set_body_state(body);
    }
    else
    {
        movement.set_body_state(body);
        movement.set_mental_state(mental);
    }
}

// Rally point of an orderly withdrawal: where the NPC was last calm, else its smart terrain, if either lies away
// from the threat and within reach.
bool rally_point(const CAI_Stalker& npc, const MoraleState& s, const Fvector& threat, Fvector& result)
{
    const Fvector& position = npc.Position();
    const float distance = position.distance_to(threat);
    const auto usable = [&](const Fvector& point) {
        return position.distance_to(point) <= g_cfg.rally_max_m && threat.distance_to(point) > distance;
    };
    if (s.safe_time && usable(s.safe_pos))
    {
        result = s.safe_pos;
        return true;
    }

    if (!ai().get_alife())
        return false;
    const auto* self = smart_cast<const CSE_ALifeMonsterAbstract*>(ai().alife().objects().object(npc.ID(), true));
    if (!self || self->m_smart_terrain_id == no_id)
        return false;
    const CSE_ALifeDynamicObject* smart = ai().alife().objects().object(self->m_smart_terrain_id, true);
    if (!smart || !ai().game_graph().valid_vertex_id(smart->m_tGraphID) ||
        ai().game_graph().vertex(smart->m_tGraphID)->level_id() != ai().level_graph().level_id() ||
        !usable(smart->o_Position))
    {
        return false;
    }
    result = smart->o_Position;
    return true;
}

const CCoverPoint* orderly_cover(CAI_Stalker& npc, const MoraleState& s, const Fvector& threat, float distance)
{
    const Fvector& position = npc.Position();
    const Fvector to_threat = flat_direction(position, threat);
    const float back_cos = _cos(deg2rad(g_cfg.retreat_back_angle));
    Fvector rally;
    const bool has_rally = rally_point(npc, s, threat, rally);
    const float rally_distance = has_rally ? position.distance_to(rally) : 0.f;
    const float step = _max(1.f, g_cfg.orderly_step_m);

    return choose_cover(npc, step, [&](const CCoverPoint& cover) {
        const float enemy_distance = threat.distance_to(cover.position());
        const float gain = enemy_distance - distance;
        if (gain < g_cfg.orderly_min_gain_m || enemy_distance < g_cfg.retreat_min_enemy_m)
            return reject;
        const float travel = position.distance_to(cover.position());
        // Never a path that starts toward the enemy.
        if (travel < g_cfg.arrive_m || flat_direction(position, cover.position()).dotproduct(to_threat) > back_cos)
            return reject;

        float value = g_cfg.cover_w_gain * gain / step +
            g_cfg.cover_w_protect * protection(cover.level_vertex_id(), cover.position(), threat) -
            g_cfg.cover_w_travel * travel / step;
        if (has_rally)
        {
            const float progress = (rally_distance - cover.position().distance_to(rally)) / step;
            value += g_cfg.cover_w_rally * clampr(progress, -1.f, 1.f);
        }
        return value;
    });
}

const CCoverPoint* scatter_cover(CAI_Stalker& npc, const MoraleState& s, const Fvector& threat, float distance)
{
    const Fvector& position = npc.Position();
    const float cone = _cos(deg2rad(g_cfg.scatter_cone));
    const float reach = _max(1.f, g_cfg.scatter_dist);

    return choose_cover(npc, g_cfg.scatter_search_m, [&](const CCoverPoint& cover) {
        const float travel = position.distance_to(cover.position());
        const float align = flat_direction(position, cover.position()).dotproduct(s.scatter_dir);
        const float enemy_distance = threat.distance_to(cover.position());
        if (travel < g_cfg.arrive_m || align < cone || enemy_distance <= distance)
            return reject;
        return align + g_cfg.cover_w_protect * protection(cover.level_vertex_id(), cover.position(), threat) +
            g_cfg.cover_w_gain * (enemy_distance - distance) / reach -
            g_cfg.cover_w_travel * _abs(travel - reach) / reach;
    });
}

// Out of the enemy's sight after a run: the nearest cover that hides from him, never closer to him.
const CCoverPoint* hide_cover(CAI_Stalker& npc, const Fvector& threat)
{
    const Fvector& position = npc.Position();
    const float distance = position.distance_to(threat);
    const float radius = _max(1.f, g_cfg.scatter_hide_radius);

    return choose_cover(npc, radius, [&](const CCoverPoint& cover) {
        const float value = protection(cover.level_vertex_id(), cover.position(), threat);
        if (value < g_cfg.in_cover_protection || threat.distance_to(cover.position()) < distance - g_cfg.arrive_m)
            return reject;
        return g_cfg.cover_w_protect * value - g_cfg.cover_w_travel * position.distance_to(cover.position()) / radius;
    });
}

// A fanatic's "retreat": another cover to the side, never farther from the fight.
const CCoverPoint* relocate_cover(CAI_Stalker& npc, const Fvector& threat, float distance)
{
    const Fvector& position = npc.Position();
    const Fvector bearing = flat_direction(threat, position);
    const float lateral_cos = _cos(deg2rad(g_cfg.relocate_min_angle));
    const float radius = _max(1.f, g_cfg.relocate_radius);

    return choose_cover(npc, radius, [&](const CCoverPoint& cover) {
        const float enemy_distance = threat.distance_to(cover.position());
        if (enemy_distance > distance + g_cfg.relocate_tolerance_m || enemy_distance < g_cfg.relocate_min_enemy_m)
            return reject;
        const float travel = position.distance_to(cover.position());
        const float side = flat_direction(threat, cover.position()).dotproduct(bearing);
        // lateral: at least the minimum angle off the current bearing, and never past the enemy's flank
        if (travel < g_cfg.relocate_min_travel_m || side > lateral_cos || side < 0.f)
            return reject;
        return g_cfg.cover_w_protect * protection(cover.level_vertex_id(), cover.position(), threat) +
            g_cfg.cover_w_gain * (distance - enemy_distance) / radius - g_cfg.cover_w_travel * travel / radius;
    });
}

void look(CAI_Stalker& npc, RetreatStep& step, const CEntityAlive& enemy, const Fvector& threat, bool visible,
    bool moving, bool may_fire)
{
    if (visible && may_fire)
    {
        npc.sight().setup(CSightAction(&enemy, true, true));
        step.fire = true;
    }
    else if (moving)
        npc.sight().setup(CSightAction(SightManager::eSightTypePathDirection, false));
    else
    {
        npc.sight().setup(CSightAction(SightManager::eSightTypePosition, threat, true));
        step.aim = may_fire;
    }
}

RetreatStep surrender_step(CAI_Stalker& npc, const Fvector& threat)
{
    stay(npc, eBodyStateStand, eMentalStateFree);
    npc.sight().setup(CSightAction(SightManager::eSightTypePosition, threat, true));
    RetreatStep step;
    step.handled = true;
    return step;
}

// Withdraw cover to cover away from the enemy toward the rally point, fighting back when he shows himself.
RetreatStep orderly(CAI_Stalker& npc, MoraleState& s, const Profile& p, const CEntityAlive& enemy,
    const Fvector& threat, bool visible)
{
    const u32 t = now();
    const Fvector& position = npc.Position();
    const float distance = position.distance_to(threat);

    if (has_target(s) && !s.arrived && position.distance_to(s.target) <= g_cfg.arrive_m)
    {
        s.arrived = true;
        s.hold_until = t + ms(random(g_cfg.orderly_hold_s));
    }

    const bool far_enough = distance >= g_cfg.orderly_safe_m;
    const bool stale = !s.arrived && t >= s.replan_at && s.target.distance_to(threat) < distance;
    if (!far_enough && (!has_target(s) || (s.arrived && t >= s.hold_until) || stale))
    {
        if (const CCoverPoint* cover = orderly_cover(npc, s, threat, distance))
        {
            set_target(s, *cover);
            s.replan_at = t + ms(g_cfg.replan_s);
        }
        else if (!has_target(s))
        {
            // Nowhere to fall back to.
            if (try_surrender(npc, s, p, enemy, true))
                return surrender_step(npc, threat);
        }
        else if (s.arrived)
            s.hold_until = t + ms(random(g_cfg.orderly_hold_s));
    }

    RetreatStep step;
    step.handled = true;
    const bool moving = has_target(s) && !s.arrived && !far_enough;
    if (moving)
        move(npc, s, visible ? eMovementTypeWalk : eMovementTypeRun, eMentalStateDanger);
    else
        stay(npc, eBodyStateCrouch, eMentalStateDanger);
    look(npc, step, enemy, threat, visible, moving, true);
    return step;
}

// Run in a direction of one's own, no fire, drop into cover once out of sight.
RetreatStep scatter(CAI_Stalker& npc, MoraleState& s, const Profile& p, const CEntityAlive& enemy,
    const Fvector& threat, bool visible)
{
    const u32 t = now();
    const Fvector& position = npc.Position();
    const float distance = position.distance_to(threat);

    if (visible)
        s.hidden_since = 0;
    else if (!s.hidden_since)
        s.hidden_since = t;

    // Found again up close while hiding: run again.
    if (s.arrived && visible && distance < g_cfg.scatter_respot_m)
        clear_plan(s);

    if (s.scatter_dir.square_magnitude() < EPS)
    {
        Fvector away = flat_direction(threat, position);
        if (away.square_magnitude() < EPS)
            away.set(1.f, 0.f, 0.f);
        const float angle = deg2rad(random(g_cfg.scatter_angle)) * (::Random.randI(2) ? 1.f : -1.f);
        s.scatter_dir = rotate_y(away, angle);
    }

    if (has_target(s) && !s.arrived && position.distance_to(s.target) <= g_cfg.arrive_m)
        s.arrived = true;

    // Across open ground, out of sight for a moment, or at a spot without cover: into the nearest cover.
    const bool exposed_spot = s.arrived && !s.cover;
    const bool out_of_sight =
        !s.arrived && !s.cover && s.hidden_since && t >= s.hidden_since + ms(g_cfg.scatter_hide_s);
    if ((exposed_spot || out_of_sight) && t >= s.replan_at)
    {
        s.replan_at = t + ms(g_cfg.replan_s);
        if (const CCoverPoint* cover = hide_cover(npc, threat))
            set_target(s, *cover);
    }

    if (!has_target(s))
    {
        if (const CCoverPoint* cover = scatter_cover(npc, s, threat, distance))
            set_target(s, *cover);
        else if (const u32 vertex = vertex_toward(npc, s.scatter_dir, g_cfg.scatter_dist); vertex != u32(-1))
            set_target(s, vertex);
        else if (try_surrender(npc, s, p, enemy, visible && distance <= g_cfg.surrender_cornered_m))
            return surrender_step(npc, threat);
    }

    RetreatStep step;
    step.handled = true;
    if (has_target(s) && !s.arrived)
    {
        move(npc, s, eMovementTypeRun, eMentalStatePanic);
        npc.sight().setup(CSightAction(SightManager::eSightTypePathDirection, false));
        step.panic_sound = true;
        return step;
    }
    stay(npc, eBodyStateCrouch, eMentalStateDanger);
    npc.sight().setup(CSightAction(SightManager::eSightTypeCover, true));
    return step;
}

// Change cover sideways and keep fighting.
RetreatStep relocate(CAI_Stalker& npc, MoraleState& s, const CEntityAlive& enemy, const Fvector& threat, bool visible)
{
    const u32 t = now();
    const Fvector& position = npc.Position();
    const float distance = position.distance_to(threat);

    if (!has_target(s))
    {
        if (const CCoverPoint* cover = relocate_cover(npc, threat, distance))
        {
            set_target(s, *cover);
            if (!s.counted)
            {
                s.counted = true;
                stat_add(Stat::m_relocate, 1.f, DaAi::npc(npc)->community);
            }
        }
    }

    const bool done = !has_target(s) || position.distance_to(s.target) <= g_cfg.arrive_m ||
        t > s.break_time + ms(g_cfg.relocate_max_s);
    if (done)
        finish_relocation(s);

    RetreatStep step;
    step.handled = true;
    if (done)
        stay(npc, eBodyStateStand, eMentalStateDanger);
    else
        move(npc, s, visible ? eMovementTypeWalk : eMovementTypeRun, eMentalStateDanger);
    look(npc, step, enemy, threat, visible, !done, true);
    return step;
}
} // namespace

// ---------------------------------------------------------------------------------------------------------------
// lifetime
// ---------------------------------------------------------------------------------------------------------------

MoraleState* create(CAI_Stalker& npc)
{
    cfg();
    auto* state = xr_new<MoraleState>();
    if (const SquadState* squad = squad_of(npc))
        state->leader = squad->leader;
    return state;
}

void destroy(MoraleState* state) { xr_delete(state); }

// Morale lives in each NPC: a squad-wide morale state would let a man feel losses he never perceived.
MoraleSquad* create_squad(SquadState& squad) { return nullptr; }
void destroy_squad(MoraleSquad* state) {}
void squad_update(SquadState& squad) {}

void level_unload()
{
    g_deaths.clear();
    g_alias.clear();
    g_cfg.loaded = false;
}

void on_death(CAI_Stalker& npc, IGameObject* who)
{
    cfg();
    if (g_deaths.size() >= g_cfg.death_records && !g_deaths.empty())
        g_deaths.erase(g_deaths.begin());
    g_deaths.push_back({npc.ID(), is_leader(npc), now(), npc.Position()});
}

void on_hit(CAI_Stalker& npc, const SHit& hit)
{
    MoraleState* s = active_state(npc);
    if (!s)
        return;

    const NpcState* self = DaAi::npc(npc);
    ScopedTimer timer(Stat::p_morale_us, self->community);
    const u32 t = now();
    s->last_threat = t;
    s->quiet = false;

    const auto* shooter = smart_cast<const CEntityAlive*>(hit.initiator());
    const bool friendly = shooter && shooter != &npc && npc.tfGetRelationType(shooter) == ALife::eRelationTypeFriend;
    const float amount =
        (g_cfg.fear_hit + g_cfg.fear_hit_dmg * hit.damage()) * (friendly ? g_cfg.fear_friendly_hit : 1.f);
    add_fear(*s, amount * fear_sensitivity(profile(npc), self->band));

    // Shot at while giving up: run for it.
    if (s->broken && s->style == Style::surrender && !friendly)
    {
        s->style = Style::scatter;
        s->counted = false;
        clear_plan(*s);
    }
}

void on_message(CAI_Stalker& npc, const Comms::Message& message)
{
    MoraleState* s = active_state(npc);
    if (!s)
        return;
    s->quiet = false;

    const NpcState* self = DaAi::npc(npc);
    const Profile& p = profile(npc);
    const float sensitivity = fear_sensitivity(p, self->band);
    const bool from_mate = find_mate(*s, message.sender);
    const bool from_leader = message.sender == s->leader && message.sender != npc.ID();

    // Deaths (man_down / leader_down, heard dying cries) arrive through on_casualty; comms also uses man_down with
    // extra = 1 for a mate who is only wounded.
    using Comms::Kind;
    switch (message.kind)
    {
    case Kind::taking_fire:
    case Kind::grenade:
    case Kind::help:
        if (from_mate)
            s->last_threat = now();
        break;
    case Kind::fall_back:
        if (const CEntityAlive* enemy = npc.memory().enemy().selected();
            from_leader && enemy && !s->broken && p.rout_style == RoutStyle::orderly)
        {
            // The leader orders the withdrawal: the squad goes as a unit.
            begin_break(npc, *s, p, *enemy, true);
        }
        else if (from_mate)
            add_fear(*s, g_cfg.fear_mate_fallback * sensitivity);
        break;
    case Kind::surrender:
        if (from_mate)
            add_fear(*s, g_cfg.fear_mate_fallback * sensitivity);
        break;
    case Kind::attack:
        if (from_leader)
            add_fear(*s, -g_cfg.order_relief);
        break;
    default: break;
    }
}

void on_casualty(CAI_Stalker& npc, const CAI_Stalker& victim, bool was_leader, Source source)
{
    // A heard cry tells how close it was; a report does not.
    const bool reported = source >= Source::report_voice && source <= Source::report_hq;
    if (MoraleState* s = active_state(npc))
        learn_death(npc, *s, victim.ID(), was_leader, source, reported ? nullptr : &victim.Position());
}

// ---------------------------------------------------------------------------------------------------------------
// evaluation
// ---------------------------------------------------------------------------------------------------------------

void update(CAI_Stalker& npc, float)
{
    NpcState* self = DaAi::npc(npc);
    MoraleState* s = self ? self->morale : nullptr;
    if (!s)
        return;

    if (!feature(Feature::morale))
    {
        end_episode(*s);
        s->level = s->raw_level = u8(Level::steady);
        s->last_update = 0;
        return;
    }

    const u32 t = now();
    // Every step below is a rate times the elapsed time, so a calm NPC is simply evaluated less often.
    const u32 period = s->quiet && !npc.memory().enemy().selected() ? g_cfg.quiet_update_ms : g_cfg.update_ms;
    if (s->last_update && t < s->last_update + period)
        return;
    const float elapsed = s->last_update ? float(t - s->last_update) / 1000.f : 0.f;
    s->last_update = t;
    ScopedTimer timer(Stat::p_morale_us, self->community);

    const Profile& p = profile(npc);
    const float sensitivity = fear_sensitivity(p, self->band);
    const SquadState* squad = squad_of(npc);
    const CEntityAlive* selected = npc.memory().enemy().selected();
    const auto engaged = [&] { return selected || (s->last_threat && t < s->last_threat + ms(g_cfg.calm_reset_s)); };

    expire_deaths();
    sync_mates(npc, *s, squad);
    sync_leader(*s, squad);
    perceive_deaths(npc, *s, sensitivity, engaged());

    // own condition; the weapon in hand or the last choice (the weapon choice itself is a Lua call the planner makes)
    const float health = npc.conditions().GetHealth();
    const CInventoryItem* weapon = held_weapon(npc);
    const auto* gun = smart_cast<const CWeapon*>(weapon);
    s->wounded = health < g_cfg.wounded_health;
    s->armour = u8(armour_class(npc));
    s->low_ammo = gun && !npc.infinite_ammo() && gun->GetSuitableAmmoTotal() < gun->GetAmmoMagSize();
    update_stamina(npc, *s, p, elapsed, health);

    // Known friendly strength: the NPC, the mates it believes alive (their state refreshed while seen) and friendly
    // fighters in sight. A mate or ally seen running is catching.
    float friends = g_cfg.band_strength[band_index(self->band)] * human_strength(npc, weapon);
    for (auto& mate : s->mates)
    {
        const NpcState* other = DaAi::npc(mate.id);
        if (other && other->owner && !other->dead && Know::sees_now(npc, other->owner))
        {
            mate.strength = mate_strength(*other->owner, other->band);
            if (other->morale && other->morale->broken)
                add_fear(*s, g_cfg.fear_contagion * elapsed * sensitivity);
        }
        friends += mate.strength;
    }
    s->allies = 0;
    for (const auto& seen : npc.memory().visual().objects())
    {
        const auto* ally = smart_cast<const CEntityAlive*>(seen.m_object.get());
        if (!ally || ally == &npc || !ally->g_Alive() || find_mate(*s, ally->ID()) ||
            !smart_cast<const CInventoryOwner*>(ally) ||
            npc.Position().distance_to(ally->Position()) > g_cfg.ally_radius ||
            npc.tfGetRelationType(ally) != ALife::eRelationTypeFriend || !Know::sees_now(npc, ally))
        {
            continue;
        }
        friends += g_cfg.ally_weight * human_strength(*ally, visible_weapon(*ally));
        s->allies = u8(_min(255, s->allies + 1));
        if (const auto* stalker = smart_cast<const CAI_Stalker*>(ally))
        {
            if (const MoraleState* other = state_of(*stalker); other && other->broken)
                add_fear(*s, g_cfg.fear_contagion * elapsed * sensitivity);
        }
    }

    // Known enemy strength: attributes only from the NPC's own sightings; an enemy known only by report or sound
    // counts at the unknown strength.
    const u32 sighting_memory = ms(g_cfg.sighting_memory_s);
    s->sightings.erase(std::remove_if(s->sightings.begin(), s->sightings.end(),
                           [&](const auto& sighting) { return t > sighting.time + sighting_memory; }),
        s->sightings.end());
    float enemies = 0.f;
    size_t foes = 0;
    for (const CEntityAlive* enemy : npc.memory().enemy().objects())
    {
        if (!enemy)
            continue;
        if (Know::sees_now(npc, enemy))
        {
            sample_enemy(*s, enemy->ID(), enemy_strength(*enemy), t);
            if (Know::known_distance(npc, *enemy) <= g_cfg.threat_distance_m)
                s->last_threat = t;
        }
        const auto* sighting = sighting_of(*s, enemy->ID());
        enemies += sighting ? sighting->strength : g_cfg.unknown_enemy_strength;
        ++foes;
    }
    const float ratio_max = _max(1.f, g_cfg.ratio_max);
    s->ratio = enemies > 0.f ? clampr(friends / enemies, 1.f / ratio_max, ratio_max) : ratio_max;

    // other fear sources
    const float suppression = Sense::suppression(npc);
    if (suppression >= g_cfg.threat_suppression)
        s->last_threat = t;
    add_fear(*s, suppression * g_cfg.fear_supp * elapsed * sensitivity);
    if (const CDangerObject* danger = npc.memory().danger().selected();
        danger && danger->type() == CDangerObject::eDangerTypeGrenade && danger->time() > s->last_grenade &&
        npc.Position().distance_to(danger->position()) <= g_cfg.fear_grenade_m)
    {
        s->last_grenade = danger->time();
        s->last_threat = t;
        add_fear(*s, g_cfg.fear_grenade * sensitivity);
    }

    // Fear fades, faster in cover.
    const Fvector threat = selected ? Know::known_position(npc, *selected) : npc.Position();
    const bool in_cover = selected &&
        protection(npc.ai_location().level_vertex_id(), npc.Position(), threat) >= g_cfg.in_cover_protection;
    const float tau =
        _max(1.f, p.recover_s * g_cfg.fear_decay_k) / (in_cover ? _max(1.f, g_cfg.cover_decay_mult) : 1.f);
    s->fear = clampr(s->fear - s->fear * _min(1.f, elapsed / tau), 0.f, 1.f);

    // Calm: the squad as it stands now is the baseline for the next fight; the spot is a rally point.
    if (!engaged() && !s->broken)
    {
        reset_engagement(*s);
        if (t >= s->safe_time + ms(g_cfg.safe_record_s) &&
            ai().level_graph().valid_vertex_id(npc.ai_location().level_vertex_id()))
        {
            s->safe_pos = npc.Position();
            s->safe_time = t;
        }
    }

    // confidence (Days Gone form) and its level
    const float loss_fraction = s->baseline ? _min(1.f, float(s->losses) / float(s->baseline)) : 0.f;
    const bool contact = leader_in_contact(npc, *s);
    float confidence = g_cfg.conf_base + g_cfg.ratio_k * std::log2(s->ratio) +
        g_cfg.courage_k * (p.courage - g_cfg.courage_middle) - g_cfg.health_k * (1.f - health) -
        (s->low_ammo ? g_cfg.ammo_k : 0.f) - g_cfg.fear_k * s->fear - g_cfg.loss_k * loss_fraction +
        _min(g_cfg.kill_max, g_cfg.kill_k * s->enemy_kills) + (contact ? g_cfg.leader_conf : 0.f);
    if (p.fanatic)
        confidence = _max(confidence, g_cfg.levels[size_t(Level::worried)] + g_cfg.hysteresis);
    s->raw_level = u8(level_of(confidence, s->raw_level));
    // A man breaks over what the fight has cost and how many it is against, not over a better gun or a bullet in him:
    // who has lost nobody and stands man to man fights on.
    const bool losing = s->losses || foes > 1 + s->mates.size() + s->allies;
    if (!losing)
        s->raw_level = _max(s->raw_level, u8(Level::worried));

    // breaking and recovering
    const bool threatened = s->last_threat && t <= s->last_threat + ms(g_cfg.threat_window_s);
    if (!s->broken)
    {
        if (selected && p.rout_style != RoutStyle::never && t >= s->cooldown_until)
        {
            const float shift = break_shift(npc, *s, p, *selected, contact, self->community);
            const bool casualties = s->losses && p.break_cas < 1.f && loss_fraction >= p.break_cas + shift &&
                s->ratio < _max(1.f, p.winning_ratio);
            if (threatened && losing && s->ratio < p.break_ratio * (1.f - shift))
                s->low_ratio_since = s->low_ratio_since ? s->low_ratio_since : t;
            else
                s->low_ratio_since = 0;
            const bool outmatched = s->low_ratio_since && t >= s->low_ratio_since + ms(g_cfg.ratio_hold_s);
            const bool terrified = !p.fanatic && threatened && s->raw_level == u8(Level::panicked);
            if (casualties || outmatched || terrified)
                begin_break(npc, *s, p, *selected, false);
        }
    }
    else if (s->style == Style::relocate)
    {
        if (t > s->break_time + ms(g_cfg.relocate_max_s))
            finish_relocation(*s);
    }
    else if (t >= s->last_threat + ms(p.recover_s))
    {
        end_episode(*s);
        reset_engagement(*s);
        stat_add(Stat::m_recovered, 1.f, self->community);
    }

    const u8 previous = s->level;
    if (s->broken && s->style != Style::relocate)
        s->level = u8(s->style == Style::surrender ? Level::surrendered : Level::panicked);
    else if (s->wounded && threatened && !p.fanatic)
    {
        // Hurt under fire, a man looks for cover first (tactics falls back from a worried NPC in the open).
        s->level = _min(s->raw_level, g_cfg.wounded_max_level);
    }
    else
        s->level = s->raw_level;
    if (s->level == u8(Level::worried) && previous != u8(Level::worried))
        stat_add(Stat::m_worried, 1.f, self->community);

    call_for_help(npc, *s, p, health, threatened);
    s->quiet = !engaged() && !s->broken && !s->down && !s->wounded;
}

// ---------------------------------------------------------------------------------------------------------------
// queries
// ---------------------------------------------------------------------------------------------------------------

Level level(const CAI_Stalker& npc)
{
    const MoraleState* s = active_state(npc);
    return s ? Level(s->level) : Level::steady;
}

float fear(const CAI_Stalker& npc)
{
    const MoraleState* s = active_state(npc);
    return s ? s->fear : 0.f;
}

float aggression(const CAI_Stalker& npc)
{
    const Profile& p = profile(npc);
    const MoraleState* s = active_state(npc);
    if (!s)
        return p.aggr;
    const float base = s->ratio >= p.winning_ratio ? _max(p.aggr, p.aggr_winning) : p.aggr;
    // A man giving himself up has no heart for the fight.
    const size_t level_index = s->level == u8(Level::surrendered) ? size_t(Level::panicked) : s->level;
    const float heart = g_cfg.level_aggr[_min(level_index, std::size(g_cfg.level_aggr) - 1)];
    float result = base + heart + g_cfg.armour_aggr[s->armour] + (s->wounded ? g_cfg.wounded_aggr : 0.f) +
        (s->low_ammo ? g_cfg.low_ammo_aggr : 0.f) + (p.fanatic ? 0.f : g_cfg.fear_aggr * s->fear);
    // A heroic fanatic pushes, wounds or not.
    if (p.fanatic && s->level == u8(Level::heroic))
        result = _max(result, g_cfg.fanatic_push_aggr);
    return clampr(result, 0.f, 1.f);
}

float cover(const CAI_Stalker& npc)
{
    const Profile& p = profile(npc);
    const MoraleState* s = active_state(npc);
    return s ? clampr(p.cover + g_cfg.armour_cover[s->armour], 0.f, 1.f) : p.cover;
}

bool sworn_enemy(const CAI_Stalker& npc, const CEntityAlive& enemy)
{
    const auto* owner = smart_cast<const CInventoryOwner*>(&enemy);
    if (!owner || cfg().sworn.empty())
        return false;
    const int a = base_community(npc.Community());
    const int b = base_community(owner->Community());
    return std::any_of(g_cfg.sworn.begin(), g_cfg.sworn.end(), [a, b](const auto& pair) {
        return (pair.first == a && pair.second == b) || (pair.first == b && pair.second == a);
    });
}

u16 believed_leader(const CAI_Stalker& npc)
{
    if (const MoraleState* s = active_state(npc))
        return s->leader;
    const SquadState* squad = squad_of(npc);
    return squad ? squad->leader : no_id;
}

bool panicking(const CAI_Stalker& npc)
{
    const MoraleState* s = active_state(npc);
    return s && s->broken;
}

float accuracy_mult(const CAI_Stalker& npc)
{
    // Covering fire while withdrawing is hasty.
    const MoraleState* s = active_state(npc);
    return s && s->broken && s->style == Style::orderly ? 1.f + g_cfg.acc_withdraw : 1.f;
}

float stamina(const CAI_Stalker& npc)
{
    const MoraleState* s = active_state(npc);
    return s ? s->stamina : 1.f;
}

bool tired(const CAI_Stalker& npc)
{
    const MoraleState* s = active_state(npc);
    return s && s->stamina < g_cfg.stamina_tired;
}

bool winded(const CAI_Stalker& npc)
{
    const MoraleState* s = active_state(npc);
    return s && s->winded;
}

// ---------------------------------------------------------------------------------------------------------------
// retreat action
// ---------------------------------------------------------------------------------------------------------------

void retreat_begin(CAI_Stalker& npc)
{
    if (MoraleState* s = active_state(npc); s && s->broken && s->style != Style::relocate)
        clear_plan(*s);
}

void retreat_end(CAI_Stalker& npc)
{
    if (MoraleState* s = state_of(npc))
        clear_plan(*s);
}

RetreatStep retreat_execute(CStalkerActionRetreatFromEnemy& action)
{
    CAI_Stalker& npc = action.object();
    MoraleState* s = active_state(npc);
    const CEntityAlive* enemy = npc.memory().enemy().selected();
    if (!s || !s->broken || !enemy)
        return {};

    const NpcState* self = DaAi::npc(npc);
    ScopedTimer timer(Stat::p_morale_us, self->community);
    if (!s->counted && s->style != Style::relocate)
    {
        s->counted = true;
        switch (s->style)
        {
        case Style::orderly: stat_add(Stat::m_retreat_orderly, 1.f, self->community); break;
        case Style::scatter: stat_add(Stat::m_retreat_scatter, 1.f, self->community); break;
        case Style::surrender: stat_add(Stat::m_surrender, 1.f, self->community); break;
        default: break;
        }
    }

    const Profile& p = profile(npc);
    const Fvector threat = Know::known_position(npc, *enemy);
    const bool visible = Know::sees_now(npc, enemy);
    switch (s->style)
    {
    case Style::orderly: return orderly(npc, *s, p, *enemy, threat, visible);
    case Style::scatter: return scatter(npc, *s, p, *enemy, threat, visible);
    case Style::relocate: return relocate(npc, *s, *enemy, threat, visible);
    case Style::surrender: return surrender_step(npc, threat);
    default: return {};
    }
}
} // namespace DaAi::Morale
