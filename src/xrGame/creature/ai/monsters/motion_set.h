// Copyright (c) 2026 Grizzly
// Released under the MIT licence, see License.txt
//
// The motions of a creature as data: which of its model play for whatever it does, how fast it goes meanwhile and how
// one leads to another. Rows of words, the same in the tables of the engine (creature_rows.h) and in a config:
//
//   motion.<place>          = <name>[, <gait>][, <pose>][, <number>][, fx][, optional] [| another, without it]
//   effects                 = <hit from the front>, <the back>, <the left>, <the right>: what `fx` plays
//   action.<action>         = <place>; a model without it stands
//   replace.<when>.<place>  = <place>
//   pass.<from>.<to>        = <place>[, chain]: played in between; from and to are places or poses
//   speed_up.<place>        = <place it speeds up from>
//
// "off" takes a row out.
#pragma once

#include "creature/ai/monsters/ai_monster_defs.h"
#include "creature/ai/monsters/row_text.h"

#include <array>

class MotionSet
{
public:
    static constexpr size_t action_count = ACT_HOME_WALK_SMELLING + 1;

    struct Motion
    {
        shared_str prefix; // the name in the model without its number
        shared_str own_gait; // the key of the creature's section with the speeds; empty: those of `gait`
        u32 gait{}; // MonsterMovement
        EPState pose{PS_STAND};
        s8 number{-1}; // the only one to play; -1: any the model has
        bool effects{};
        bool optional{};
    };

    // A motion or, of none, whatever is played in the pose.
    struct Moment
    {
        EMotionAnim motion{eAnimUndefined};
        EPState pose{PS_STAND};

        bool fits(EMotionAnim now, EPState now_pose) const
        {
            return motion == eAnimUndefined ? pose == now_pose : motion == now;
        }
        bool operator==(const Moment&) const = default;
    };

    struct Pass
    {
        Moment from;
        Moment to;
        EMotionAnim by;
        bool chain; // and another pass may follow it
    };

    // The more particular first: the first that is so has its way.
    enum class When : u8
    {
        Swoops,
        Sits,
        Glides,
        Flies,
        Falls,
        Climbs,
        Damaged,
        TurnsLeft,
        TurnsRight,
    };

    struct Replacement
    {
        When when;
        EMotionAnim from;
        EMotionAnim to;
    };

    struct SpeedUp
    {
        EMotionAnim from;
        EMotionAnim to;
    };

    MotionSet();

    RowText::Reading read(const RowText::Row& row, xr_string& mistake);

    // In the order they are tried.
    std::span<const Motion> motions(EMotionAnim place) const { return m_motions[place]; }
    const SAnimItem::Effects& effects() const { return m_effects; }
    EMotionAnim of(EAction action) const { return action < action_count ? m_actions[action] : eAnimUndefined; }
    std::span<const Replacement> replacements() const { return m_replacements; }
    std::span<const Pass> passes() const { return m_passes; }
    std::span<const SpeedUp> speed_ups() const { return m_speed_ups; }

    static EMotionAnim place(std::string_view name); // eAnimUndefined: there is none of the name
    static std::string_view name(EMotionAnim place);
    // A gait by its word: the speeds of a common one or, of a key of the creature's section, the key.
    static bool gait_of(std::string_view word, u32& speeds, shared_str& own);

private:
    std::array<xr_vector<Motion>, eAnimCount> m_motions;
    std::array<EMotionAnim, action_count> m_actions;
    xr_vector<Replacement> m_replacements; // by the reason
    xr_vector<Pass> m_passes; // the more exact first
    xr_vector<SpeedUp> m_speed_ups;
    SAnimItem::Effects m_effects;

    bool read_motions(EMotionAnim place, std::string_view words, xr_string& mistake);
    bool read_effects(std::string_view words, xr_string& mistake);
    bool read_action(std::string_view action, std::string_view words, xr_string& mistake);
    bool read_replacement(std::string_view what, std::string_view words, xr_string& mistake);
    bool read_pass(std::string_view what, std::string_view words, xr_string& mistake);
    bool read_speed_up(std::string_view to, std::string_view words, xr_string& mistake);
};
