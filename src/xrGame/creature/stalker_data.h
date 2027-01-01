// Copyright (c) 2026 Grizzly
// Released under the MIT licence, see License.txt
//
// What several files of a stalker read of configs\engine: stalker.ltx, stalker_combat.ltx, stalker_cover.ltx,
// stalker_danger.ltx and stalker_voice.ltx.
#pragma once

#include "xrCore/Tuning.h"

// Where a cover is looked for and what is thought of it, in metres.
struct StalkerCoverData
{
    float around, farther_around;
    float enemy_nearest, enemy_farthest;

    void Read(const Tuning::Section& in)
    {
        in(around, "around", 0.f);
        in(farther_around, "farther_around", 0.f);
        in(enemy_nearest, "enemy_nearest", 0.f);
        in(enemy_farthest, "enemy_farthest", enemy_nearest);
    }
};
inline const Tuning::Table<StalkerCoverData> g_stalker_cover{"engine_stalker_cover"};

// Milliseconds before a phrase and after it, of which CSoundPlayer::play takes the most first.
struct StalkerPausesData
{
    struct Pause
    {
        u32 least, most;
    };
    Pause after_attack, after_backup, before_need_backup, after_need_backup, after_panic, after_search, after_enemy_lost;
    Pause before_tolls, before_wounded, before_humming, before_friendly_grenade;

    void Read(const Tuning::Section& in)
    {
        const auto read = [&in](Pause& pause, pcstr key) {
            Ivector2 pair{};
            in(pair, key, 0, type_max<s32>);
            pause = {u32(pair.x), u32(pair.y)};
        };
        read(after_attack, "after_attack");
        read(after_backup, "after_backup");
        read(before_need_backup, "before_need_backup");
        read(after_need_backup, "after_need_backup");
        read(after_panic, "after_panic");
        read(after_search, "after_search");
        read(after_enemy_lost, "after_enemy_lost");
        read(before_tolls, "before_tolls");
        read(before_wounded, "before_wounded");
        read(before_humming, "before_humming");
        read(before_friendly_grenade, "before_friendly_grenade");
    }
};
inline const Tuning::Table<StalkerPausesData> g_stalker_pauses{"engine_stalker_voice_pauses"};

struct StalkerIdleData
{
    Ivector2 weapon_ready_for; // ms
    u32 keeps_task;

    void Read(const Tuning::Section& in)
    {
        in(weapon_ready_for, "weapon_ready_for", 0, type_max<s32>);
        in(keeps_task, "keeps_task");
    }
};
inline const Tuning::Table<StalkerIdleData> g_stalker_idle{"engine_stalker_idle"};

struct StalkerCombatData
{
    u32 lasts_after, danger_after, fresh_contact; // ms
    Ivector2 holds;
    float wounded_reached, looks_out_from;

    void Read(const Tuning::Section& in)
    {
        in(lasts_after, "lasts_after");
        in(danger_after, "danger_after");
        in(fresh_contact, "fresh_contact");
        in(holds, "holds", 0, type_max<s32>);
        in(wounded_reached, "wounded_reached");
        in(looks_out_from, "looks_out_from");
    }
};
inline const Tuning::Table<StalkerCombatData> g_stalker_combat{"engine_stalker_combat"};

struct StalkerDangerData
{
    u32 left_cover_for, stays_after, looks_out_for; // ms
    float left_cover_around, sprints_over, at_cover, same_cover_within, searches_at;
    Ivector2 holds;

    void Read(const Tuning::Section& in)
    {
        in(left_cover_for, "left_cover_for");
        in(left_cover_around, "left_cover_around");
        in(stays_after, "stays_after");
        in(sprints_over, "sprints_over");
        in(looks_out_for, "looks_out_for");
        in(at_cover, "at_cover");
        in(same_cover_within, "same_cover_within");
        in(searches_at, "searches_at");
        in(holds, "holds", 0, type_max<s32>);
    }
};
inline const Tuning::Table<StalkerDangerData> g_stalker_danger{"engine_stalker_danger"};
