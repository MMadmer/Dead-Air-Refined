// Copyright (c) 2026 Grizzly
// Released under the MIT licence, see License.txt
#include "StdAfx.h"

#include "creature/ai/monsters/brain_rows.h"
#include "creature/ai/monsters/row_text.h"

namespace BrainRows
{
namespace
{
using Skills::Row;

constexpr Row bloodsucker_rows[] = {
    {"drag", "1000, Custom, drags"},
    {"busy", "990, none, busy"},
    {"vampire", "850, Vampire_Execute, enemy, until_done"},
    {"panic", "800, Panic, enemy, afraid"},
    {"attack", "700, Attack, enemy"},
    {"hit", "600, Hitted, hit"},
    {"interest", "500, HearInterestingSound, hears_interesting"},
    {"alarm", "400, HearDangerousSound, hears_dangerous"},
    {"eat", "300, Eat, corpse, until_done"},
    {"rest", "0, Rest"},
};

constexpr Row boar_rows[] = {
    {"controlled", "900, Controlled, controlled"},
    {"panic", "800, Panic, enemy, afraid"},
    {"attack", "700, Attack, enemy"},
    {"hit", "600, Hitted, hit"},
    {"interest", "500, HearInterestingSound, hears_interesting"},
    {"alarm", "400, HearDangerousSound, hears_dangerous"},
    {"eat", "300, Eat, corpse, until_done"},
    {"rest", "0, Rest"},
};

constexpr Row burer_rows[] = {
    {"panic", "800, Panic, enemy, afraid"},
    {"attack", "700, Attack, enemy"},
    {"hit", "600, Hitted, hit_within:10000"},
    {"interest", "500, HearInterestingSound, hears_interesting"},
    {"alarm", "400, HearDangerousSound, hears_dangerous"},
    {"eat", "300, Eat, corpse, until_done"},
    {"rest", "0, Rest"},
};

constexpr Row cat_rows[] = {
    {"panic", "800, Panic, enemy, afraid"},
    {"attack", "700, Attack, enemy"},
    {"hit", "600, Hitted, hit"},
    {"alarm", "500, HearDangerousSound, hears_dangerous"},
    {"interest", "400, HearInterestingSound, hears_interesting"},
    {"eat", "300, Eat, corpse, until_done"},
    {"rest", "0, Rest"},
};

constexpr Row chimera_rows[] = {
    {"panic", "800, Panic, enemy, afraid"},
    {"attack", "700, Attack, enemy"},
    {"alarm", "500, HearDangerousSound, hears_dangerous"},
    {"interest", "400, HearInterestingSound, hears_interesting"},
    {"eat", "300, Eat, corpse, until_done"},
    {"rest", "0, Rest"},
};

constexpr Row controller_rows[] = {
    {"attack", "700, Attack, enemy"},
    {"hit", "600, Hitted, hit"},
    {"interest", "500, HearInterestingSound, hears_interesting"},
    {"alarm", "400, HearDangerousSound, hears_dangerous"},
    {"eat", "300, Eat, corpse, until_done"},
    {"rest", "0, Rest"},
};

constexpr Row dog_rows[] = {
    {"controlled", "900, Controlled, controlled"},
    {"panic", "800, Panic, engaged, afraid"},
    {"attack", "700, Attack, engaged"},
    {"hit", "600, Hitted, hit"},
    {"interest", "500, HearInterestingSound, hears_interesting"},
    {"alarm", "400, HearDangerousSound, hears_dangerous"},
    {"busy", "350, none, busy"},
    {"eat", "300, Eat, corpse, until_done"},
    {"rest", "0, Rest"},
};

constexpr Row flesh_rows[] = {
    {"controlled", "900, Controlled, controlled"},
    {"panic", "800, Panic, enemy, afraid, !hit"},
    {"attack", "700, Attack, enemy"},
    {"hit", "600, Hitted, hit"},
    {"startled", "510, HearDangerousSound, social, hears_interesting, sound_nearer:5"},
    {"interest", "500, HearInterestingSound, hears_interesting, !social"},
    {"listen", "490, RaiseHead, social, hears_interesting, until_done, rested:8000"},
    {"alarm", "400, HearDangerousSound, hears_dangerous, !social"},
    {"near_shot", "395, HearDangerousSound, social, hears_dangerous, sound_nearer:60"},
    {"far_shot", "390, RaiseHead, social, hears_dangerous, until_done, rested:8000"},
    {"eat", "300, Eat, corpse, until_done"},
    {"rest", "0, Rest"},
};

constexpr Row fracture_rows[] = {
    {"panic", "800, Panic, enemy, afraid"},
    {"attack", "700, Attack, enemy"},
    {"hit", "600, Hitted, hit"},
    {"alarm", "500, HearDangerousSound, hears_dangerous"},
    {"interest", "400, HearDangerousSound, hears_interesting"},
    {"eat", "300, Eat, corpse, until_done"},
    {"rest", "0, Rest"},
};

constexpr Row poltergeist_rows[] = {
    {"attack", "700, Attack_AttackHidden, engaged"},
    {"rest", "0, Rest"},
};

constexpr Row pseudodog_rows[] = {
    {"panic", "800, Panic, enemy, afraid"},
    {"attack", "700, Attack, enemy"},
    {"hit", "600, Hitted, hit"},
    {"interest", "500, HearInterestingSound, hears_interesting"},
    {"alarm", "400, HearDangerousSound, hears_dangerous"},
    {"eat", "300, Eat, corpse, until_done"},
    {"rest", "0, Rest"},
};

constexpr Row psy_dog_rows[] = {
    {"hide", "850, Attack_Psy, enemy_is_actor, hides"},
    {"panic", "800, Panic, enemy, afraid"},
    {"attack", "700, Attack, enemy"},
    {"hit", "600, Hitted, hit"},
    {"interest", "500, HearInterestingSound, hears_interesting"},
    {"alarm", "400, HearDangerousSound, hears_dangerous"},
    {"eat", "300, Eat, corpse, until_done"},
    {"rest", "0, Rest"},
};

constexpr Row tushkano_rows[] = {
    {"controlled", "900, Controlled, controlled"},
    {"panic", "800, Panic, enemy, afraid"},
    {"attack", "700, Attack, enemy"},
    {"hit", "600, Hitted, hit"},
    {"alarm", "500, HearDangerousSound, hears_dangerous, !social"},
    {"near_shot", "495, HearDangerousSound, social, hears_dangerous, sound_nearer:60"},
    {"far_shot", "490, RaiseHead, social, hears_dangerous, until_done, rested:8000"},
    {"startled", "410, HearDangerousSound, social, hears_interesting, sound_nearer:5"},
    {"interest", "400, HearDangerousSound, hears_interesting, !social"},
    {"listen", "390, RaiseHead, social, hears_interesting, until_done, rested:8000"},
    {"eat", "300, Eat, corpse, until_done"},
    {"rest", "0, Rest"},
};

constexpr Row zombie_rows[] = {
    {"busy", "1000, none, busy"},
    {"controlled", "900, Controlled, controlled"},
    {"attack", "700, Attack, enemy"},
    {"interest", "500, HearInterestingSound, hears_interesting"},
    {"alarm", "400, HearInterestingSound, hears_dangerous"},
    {"eat", "300, Eat, corpse, until_done"},
    {"rest", "0, Rest"},
};

constexpr Row attack_rows[] = {
    {"home", "900, Attack_MoveToHomePoint, until_done"},
    {"steal", "800, Attack_Steal, until_done, opening"},
    {"camp", "700, AttackCamp, until_done, opening"},
    {"search", "600, Attack_FindEnemy, enemy_unseen:12000"},
    {"flee", "500, Attack_RunAway, until_done, !enemy_is_actor, despondent, rested:10000"},
    {"lunge", "400, Attack_RunAttack, !attacks_on_move, runs_attack, until_done, after:Attack_Run"},
    {"on_the_run", "300, Attack_OnTheRun, attacks_on_move"},
    {"melee", "200, Attack_Melee, until_done"},
    {"run", "0, Attack_Run"},
};

constexpr Row rest_rows[] = {
    {"task", "900, SmartTerrainTask, until_done"},
    {"restrictor", "800, CustomMoveToRestrictor, until_done"},
    {"home", "700, Rest_MoveToHomePoint, until_done"},
    {"squad_rest", "600, Squad_Rest, rest_ordered"},
    {"squad_follow", "500, Squad_RestFollow, follow_ordered"},
    {"round", "450, Rest_Round, social, until_done"},
    {"stroll", "400, Rest_WalkGraphPoint, strolls"},
    {"idle", "0, Rest_Idle"},
};

// Who is about by day. An hour stands before `until_done`: when it is over, so is the stay.
constexpr Row round_of_day_rows[] = {
    {"den", "400, Rest_Den, hour:21-5, until_done, rested:60000"},
    {"water", "300, Rest_Water, hour:5-8, until_done, rested:900000"},
    {"shelter", "200, Rest_Shelter, hour:12-15, until_done, rested:600000"},
    {"carrion", "100, Rest_Carrion, hour:5-21, until_done, rested:600000"},
};

constexpr Row round_of_night_rows[] = {
    {"den", "400, Rest_Den, hour:6-19, until_done, rested:60000"},
    {"water", "300, Rest_Water, hour:19-22, until_done, rested:900000"},
    {"carrion", "100, Rest_Carrion, hour:19-6, until_done, rested:600000"},
};

constexpr Row poltergeist_rest_rows[] = {
    {"task", "900, SmartTerrainTask, until_done"},
    {"restrictor", "800, CustomMoveToRestrictor, until_done"},
    {"home", "700, Rest_MoveToHomePoint, until_done"},
    {"stroll", "0, Rest_WalkGraphPoint"},
};

constexpr Row pack_rows[] = {
    {"lead", "900, front, nearest, 1"},
    {"rear", "800, behind, farthest, 1"},
    {"flank", "0, ring, nearest"},
};
} // namespace

constinit const Rows bloodsucker = bloodsucker_rows;
constinit const Rows boar = boar_rows;
constinit const Rows burer = burer_rows;
constinit const Rows cat = cat_rows;
constinit const Rows chimera = chimera_rows;
constinit const Rows controller = controller_rows;
constinit const Rows dog = dog_rows;
constinit const Rows flesh = flesh_rows;
constinit const Rows fracture = fracture_rows;
constinit const Rows poltergeist = poltergeist_rows;
constinit const Rows pseudodog = pseudodog_rows;
constinit const Rows psy_dog = psy_dog_rows;
constinit const Rows tushkano = tushkano_rows;
constinit const Rows zombie = zombie_rows;
constinit const Rows attack = attack_rows;
constinit const Rows rest = rest_rows;
constinit const Rows poltergeist_rest = poltergeist_rest_rows;
constinit const Rows round_of_day = round_of_day_rows;
constinit const Rows round_of_night = round_of_night_rows;
constinit const Rows pack = pack_rows;
} // namespace BrainRows
