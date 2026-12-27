// Copyright (c) 2026 Grizzly
// Released under the MIT licence, see License.txt
//
// Social lane: what people make of the player's weapon and company while they are at peace with him. The ladders of
// da_ai_social_rules.h run here on what each person sees; the bodies, the phrases and the logic are the scripts'
// (dead_air_x64_ai_social.script). Nobody but the player is judged, and nobody is polled: a person's own update asks.
#pragma once

#include "creature/da_ai_social_rules.h"

#include "xrCommon/xr_vector.h"

class CAI_Stalker;
class CEntityAlive;
class IGameObject;
struct SHit;

namespace DaAi
{
namespace Comms
{
struct Message;
}

// [ai:social] begin state
struct SocialState
{
    u16 id{Social::nobody};
    u32 section_crc{};
    float own{}; // Social::own_share

    Social::Person person{};
    u8 last_step{};
    bool follow{};

    Social::Role role{};
    Social::Ladder ladder;
    u16 about{Social::nobody}; // the threatened one he looks at, stands by or comes to
    bool fights{}; // by the ladder alone: no goodwill is spent
    bool dead{};

    // What was told to the scripts last.
    Social::Role told_role{};
    u8 told_step{};
    Social::Temper told_temper{};
    Social::Cause told_cause{};

    float noticing{}; // milliseconds under the weapon before he takes it in
    u32 shot_at{}; // the player's last bullet past him; 0: none
    u32 judged{}; // the incident he has been judged for
    Social::FollowClock company;

    u16 caller{Social::nobody}; // who has called for help
    Social::Cause call{};
    u32 called_at{};

    u32 next_look{}; // of the short looks at the player; 0: none
    u32 looks_until{};
};
// [ai:social] end state

namespace Social
{
SocialState* create(CAI_Stalker& npc);
void destroy(SocialState* state);
void update(CAI_Stalker& npc, float dt);
void on_hit(CAI_Stalker& npc, const SHit& hit);
void on_death(CAI_Stalker& npc, IGameObject* who);
void on_message(CAI_Stalker& npc, const Comms::Message& message);
// A bullet of the player has passed him.
void on_near_miss(CAI_Stalker& victim);

// Whether he fights this one by the ladder alone; the relation of people says "enemy" for as long.
bool fights(const CAI_Stalker& npc, const CEntityAlive& who);

// What the script says he is and how far his ladder may go; none ends a ladder at once.
void person(CAI_Stalker& npc, Person who, u8 last_step, bool follow);
// A warning has just been spoken.
void warned(CAI_Stalker& npc);
// Of the ladder he is on, else the one he would begin with.
Temper temper_of(const CAI_Stalker& npc);

// Once a frame on the main thread: the player's posture, then the steps in the order they arose.
void dispatch_script();
void level_unload();

// What people remember of the player's manner (.scov chunk AIS1): 0 nothing, 1 he was warned, 2 he went on or shot.
enum ManneredFlag : u8
{
    was_warned = 1 << 0,
    has_fought = 1 << 1
};

u8 manner(u16 id, u32 section_crc);
// The worse of what he remembered and this, for so many hours of the game from now.
void remember(u16 id, u32 section_crc, u8 level, u8 flags, float hours);
// No more than so many hours are left to him.
void fade(u16 id, u32 section_crc, float hours);

// Nothing to keep leaves the chunk empty.
void save(xr_vector<u8>& payload);
// False: the payload is not of this chunk's shape.
bool stage(const xr_vector<u8>& payload);
void clear();
void forget(u16 id);
} // namespace Social
} // namespace DaAi
