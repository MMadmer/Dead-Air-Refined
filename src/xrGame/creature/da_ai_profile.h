// Copyright (c) 2026 Grizzly
// Released under the MIT licence, see License.txt

#pragma once

// Behaviour profiles of the human NPC AI, resolved from configs/dead_air_x64_ai.ltx by specific character, community
// and rank band; weapon and armour classes; the radio trait rolled once per NPC lifetime (.scov chunk AIT1).

class CAI_Stalker;
class CEntityAlive;
class CInventoryItem;
class CSE_ALifeOnlineOfflineGroup;

namespace DaAi
{
enum class WeaponClass : u8
{
    none,
    pistol,
    smg,
    shotgun,
    rifle_old,
    rifle,
    mg,
    dmr,
    launcher,
    count
};

// Engagement band of a weapon class in metres ([ai_weapon_classes]).
struct WeaponBand
{
    float effective{};
    float engage_max{};
    float min{};
};

enum class ArmourClass : u8
{
    none,
    light,
    heavy,
    exo,
    count
};

enum class Voice : u8
{
    automatic, // hushed when the NPC's own section leaves its combat bark keys empty
    loud,
    hushed,
    none
};

enum class RoutStyle : u8
{
    orderly,
    scatter,
    relocate,
    never
};

enum class SearchStyle : u8
{
    pairs,
    single,
    straight,
    none
};

enum class Investigate : u8
{
    pair,
    single,
    none,
    advance
};

enum class Role : u8
{
    opportunist,
    suppressor,
    flanker,
    grenadier,
    rearguard,
    count
};

// A random range "lo, hi" of the ltx (react_ms = 700, 1000).
struct Range
{
    float lo{};
    float hi{};
};

// One resolved profile; lanes read profiles only through this struct. A key is read from the first section of the chain
// that has it: [ai_profile_by_character] match (+_r<band>), ai_profile_<community>_r<band>, ai_profile_<community>,
// ai_profile_default_r<band>, ai_profile_default; what even the last one does not say, [engine_npc_profile] does.
struct Profile
{
    static constexpr size_t max_chain = 6;

    shared_str section; // head of the chain
    shared_str chain[max_chain];
    u8 chain_size{};
    float rank_scale{1.f}; // [ai_rank_scale] of the rank name, already applied to react_ms and settle_s

    // perception
    Range react_ms{};
    float react_idle_ms{};
    float settle_s{};
    float hear_skill{};
    float aim_head{};
    float lead_error{};
    float light_discipline{};

    // comms
    float radio_chance[4]{}; // by band R1..R4
    float radio_leader_bonus{};
    u8 hq_relay{}; // 0 = none, else the minimum band of an HQ relay
    Range hq_delay_s{};
    Voice voice{};
    u8 gestures{}; // minimum band, 0 = never
    bool pda{};
    Range decide_ms{};
    Range understand_ms{};
    bool callouts{};

    // tactics
    float aggr{};
    // aggression while the known strength ratio is at least winning_ratio; an empty ltx value follows aggr
    float aggr_winning{};
    float winning_ratio{};
    float cover{};
    float flank{};
    float supp{};
    float supp_window_s{};
    float gren{};
    float peek{}; // an empty ltx value follows cover
    bool bounding{};
    bool fire_on_order{};
    // caught in the open by an enemy this close who sees it: return fire before moving to cover (0 = cover first)
    float return_fire_m{};
    // the ordered flanker fires at what it sees on the move (else it holds its fire until it reaches the cover)
    bool flank_fire{};
    u32 roles{}; // bit per Role
    // grenade_issue = item, count, chance: count grenades at spawn plus one more with chance (empty = none)
    shared_str grenade_item;
    u32 grenade_count{};
    float grenade_chance{};

    // morale
    float courage{};
    float break_cas{};
    float break_ratio{};
    float leader_dead{};
    RoutStyle rout_style{};
    float surrender{};
    float recover_s{};
    bool fanatic{};
    float stamina{};

    // search
    // no own sighting and no newer heard or told estimate this long: the ambush chain hands over to the search
    // (negative = never, the stock chain alone)
    float search_delay_s{};
    float search_s{};
    SearchStyle search_style{};
    Investigate investigate{};
    bool quiet_search{};
    Range giveup_stagger_s{};

    bool has_role(Role role) const { return (roles >> u32(role)) & 1u; }
};

// The NPC's resolved profile; the default one for an NPC without AI state. Never null.
const Profile& profile(const CAI_Stalker& npc);
const Profile& default_profile();
// The value of a key of the NPC's resolved profile as a string, "" when absent (Lua ai_profile). Profile keys come
// back resolved (rank scale applied, derived keys filled); other keys are read raw from the section chain. The
// buffer is reused by the next call.
pcstr profile_value(const CAI_Stalker& npc, pcstr key);

// Resolution at spawn and on reload / change of community or rank (fills NpcState::profile and band).
void resolve_profile(CAI_Stalker& npc);
void invalidate_profile(CAI_Stalker& npc);

// Rank band 1..4 of a rank value ([game_relations] rating -> [ai_rank_bands]), and of a rank or a person nobody knows.
u8 band_of_rank(int rank);
u8 unknown_band();

// Who leads of several of a squad (C22): the one the life of the world has at its head, and where it names none of them,
// the highest band, then the highest rank, then the lowest id. Whoever looks for a leader says himself which members he
// asks.
class LeaderChoice
{
public:
    explicit LeaderChoice(u16 squad);
    void Consider(u16 id, int rank);
    u16 Id() const { return m_id; } // u16(-1): nobody was considered

private:
    u16 m_named; // by the life, u16(-1): nobody
    u16 m_id{u16(-1)};
    u8 m_band{};
    int m_rank{};
};
// The leader of a squad as a whole: of everybody alive in it, online or offline. u16(-1): it has no people.
u16 leader_of(const CSE_ALifeOnlineOfflineGroup& squad);

// crc32 of the NPC's section name: the key of its trait record (AIT1).
u32 section_crc(const CAI_Stalker& npc);

// Class of a weapon section by the ordered rules of [ai_weapon_class_rules], cached per section; the item overload
// also sees an attached scope.
WeaponClass weapon_class(const CInventoryItem& item);
WeaponClass weapon_class(const shared_str& section);
pcstr weapon_class_name(WeaponClass which);
const WeaponBand& weapon_band(WeaponClass which);
// Band of an item as carried: its class band with the scoped rifle and shotgun slug modifiers.
WeaponBand weapon_band(const CInventoryItem& item);
// The weapon in the NPC's hands, else the one it last chose. Never runs the weapon choice (Lua), so it is safe for
// other NPCs and off the brain's own update.
const CInventoryItem* held_weapon(const CAI_Stalker& npc);

// Armour class of a living entity: outfit or visual override, else the outfit's fire-wound protection, else the
// entity's own fire-wound immunity.
ArmourClass armour_class(const CEntityAlive& who);

// Weapon classes and rules, read with [ai_config] at the first spawn of a level.
void load_profile_config();
// Frees the level's resolved profiles and class caches; runs after the registry, which points into them.
void profile_level_unload();

// Radio trait of 2.3.4: rolled once per NPC lifetime, kept in the session trait table and saved in AIT1.
namespace Traits
{
void roll_radio(CAI_Stalker& npc);
// Nothing to keep leaves the chunk empty; false when there is more than a chunk may hold.
[[nodiscard]] bool save(xr_vector<u8>& payload);
bool stage(const xr_vector<u8>& payload);
void clear();
void forget(u16 object_id);
} // namespace Traits
} // namespace DaAi
