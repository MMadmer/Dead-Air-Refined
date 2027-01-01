// Copyright (c) 2026 Grizzly
// Released under the MIT licence, see License.txt
//
// The special moves of a creature and what it plays at an event, as rows of data:
//
//   jump.prepare         = <motion>: gathers itself where it stands
//   jump.prepare_running = <motion>[, <gait>]: gathers itself on the run
//   jump.fly             = <motion>: no jump without it; its attack strikes whom the creature flies into
//   jump.land            = <motion>[, <gait>]
//   jump.on_order        = on: a script may send it where to jump
//   jump.runs_on         = on: the speeds of its jump are played as a run
//   jump.led             = on: of a pack only the leader is the one to jump
//   jump.up_at           = <metres>: whom stands higher by so much is jumped at by any of them, at any angle
//   turn_jump.<name>     = <left>[ > <then>], <right>[ > <then>], <degrees>[, stops_at_once][, once]
//   run_attack           = <motion>[, <motion>...]: strikes as it runs, with any of them
//   threaten             = <motion>, <seconds until it tells>[, <percent>]: with the chance, once an attack has begun
//                          and with a cry
//   on.<event>           = once <place> | hold <place>[, last]: plays the motion through, or for as long as it lasts
//
// A motion is named as in the model, a place and a gait as in motion_set.h. "off" takes a row out. A move whose
// motion the model lacks is not made.
#pragma once

#include "creature/ai/monsters/ai_monster_defs.h"
#include "creature/ai/monsters/row_text.h"

#include <array>
#include <functional>

struct CreatureMoves
{
    // A speed of the creature's motion: a common one or the key of its section with an own one.
    struct Gait
    {
        u32 speeds{u32(-1)}; // MonsterMovement; -1: it stands
        shared_str own;
    };

    struct Jump
    {
        shared_str prepare;
        shared_str prepare_running;
        shared_str fly;
        shared_str land;
        Gait prepare_gait;
        Gait land_gait;
        float up_at{flt_max};
        bool on_order{};
        bool runs_on{};
        bool led{};
    };

    struct TurnJump
    {
        shared_str name;
        shared_str left;
        shared_str left_then;
        shared_str right;
        shared_str right_then;
        float angle{}; // radians
        bool stops_at_once{};
        bool once{};
    };

    struct Threat
    {
        shared_str motion;
        float tells_at{}; // seconds
        s32 chance{-1}; // percent, once an attack; -1: whenever nothing else holds it back
    };

    struct Reaction
    {
        EMotionAnim motion{eAnimUndefined};
        bool once{};
        bool last{}; // no other event is answered with it
    };

    // In the order they are answered.
    enum class Event : u8
    {
        DragCorpse,
        CheckCorpse,
        BackAttack,
        PsiAttack,
        Threaten,
        Scared,
        Smelling,
        Count,
    };

    Jump jump;
    xr_vector<TurnJump> turn_jumps; // the smallest turn first
    Threat threat;
    xr_vector<shared_str> run_attacks;
    std::array<Reaction, size_t(Event::Count)> reactions;

    RowText::Reading read(const RowText::Row& row, xr_string& mistake);

    // Leaves what a model with these motions can do: a move that waits for the end of a motion nobody plays never ends.
    void keep_playable(const std::function<bool(const shared_str&)>& has);

    // The event a state asks a motion of its own for (ASP_...).
    static u32 asked_by(Event event);

private:
    bool read_jump(std::string_view what, std::string_view words, xr_string& mistake);
    bool read_turn_jump(std::string_view name, std::string_view words, xr_string& mistake);
    bool read_run_attack(std::string_view words, xr_string& mistake);
    bool read_threat(std::string_view words, xr_string& mistake);
    bool read_reaction(std::string_view event, std::string_view words, xr_string& mistake);
};
