// Copyright (c) 2026 Grizzly
// Released under the MIT licence, see License.txt
#include "StdAfx.h"

#include "creature/ai/monsters/motion_set.h"
#include "base/ai/monsters/monster_velocity_space.h"
#include "xrNet/Text.h"

namespace
{
using namespace std::string_view_literals;

// By EMotionAnim.
constexpr std::string_view place_names[] = {
    "stand_idle", "capture_prepare", "stand_turn_left", "stand_turn_right",
    "sit_idle", "lie_idle",
    "sit_to_sleep", "lie_to_sleep", "stand_sit_down", "stand_lie_down", "lie_stand_up", "sit_stand_up",
    "stand_lie_down_eat", "sit_lie_down", "lie_sit_up", "sleep_stand_up",
    "walk_fwd", "walk_bkwd", "walk_turn_left", "walk_turn_right",
    "run", "run_turn_left", "run_turn_right", "fast_turn",
    "attack", "attack_from_back", "attack_run",
    "eat", "sleep", "sleep_standing", "die",
    "drag_corpse", "check_corpse", "scared", "attack_jump",
    "look_around",
    "prepare_attack", "jump", "steal",
    "jump_start", "jump_glide", "jump_finish",
    "jump_left", "jump_right",
    "stand_damaged", "walk_damaged", "run_damaged",
    "sniff", "howling", "threaten",
    "misc_action_00", "misc_action_01",
    "upper_stand_idle", "upper_stand_turn_left", "upper_stand_turn_right",
    "stand_to_upper_stand", "upper_stand_to_stand",
    "upper_walk_fwd", "upper_threaten", "upper_attack",
    "attack_psi",
    "tele_raise", "tele_fire", "gravi_prepare", "gravi_fire", "shield_start", "shield_continue",
    "telekinesis",
    "home_walk_growl", "home_walk_smelling",
    "attack_on_run_left", "attack_on_run_right",
    "anti_aim_ability", "fast_stand_turn_left", "fast_stand_turn_right",
};
static_assert(std::size(place_names) == eAnimCount);

// By EAction.
constexpr std::string_view action_names[] = {
    "stand_idle", "sit_idle", "lie_idle", "walk_fwd", "walk_bkwd", "run", "capture_prepare", "eat", "sleep", "rest",
    "drag", "attack", "steal", "look_around", "home_walk_growl", "home_walk_smelling",
};
static_assert(std::size(action_names) == MotionSet::action_count);

// By EPState.
constexpr std::string_view pose_names[] = {"standing", "sitting", "lying", "upright"};

// By MotionSet::When.
constexpr std::string_view when_names[] = {
    "swoops", "sits", "glides", "flies", "falls", "climbs", "damaged", "turn_left", "turn_right"};

struct Gait
{
    std::string_view name;
    u32 speeds;
};

constexpr Gait gaits[] = {
    {"still", MonsterMovement::eVelocityParameterIdle},
    {"turn", MonsterMovement::eVelocityParameterStand},
    {"walk", MonsterMovement::eVelocityParameterWalkNormal},
    {"run", MonsterMovement::eVelocityParameterRunNormal},
    {"walk_damaged", MonsterMovement::eVelocityParameterWalkDamaged},
    {"run_damaged", MonsterMovement::eVelocityParameterRunDamaged},
    {"steal", MonsterMovement::eVelocityParameterSteal},
    {"drag", MonsterMovement::eVelocityParameterDrag},
    {"walk_smelling", MonsterMovement::eVelocityParameterWalkSmelling},
    {"walk_growl", MonsterMovement::eVelocityParameterWalkGrowl},
    {"run_attack", MonsterMovement::eVelocityParameterRunAttack},
};
constexpr std::string_view own_gaits = "Velocity_";

template <class Word, size_t Count>
bool word_of(const std::string_view (&names)[Count], std::string_view name, Word& word)
{
    const auto found = std::ranges::find(names, name);
    if (found == std::end(names))
        return false;
    word = Word(found - names);
    return true;
}

bool place_of(std::string_view name, EMotionAnim& place, xr_string& mistake)
{
    if (word_of(place_names, name, place))
        return true;
    mistake = RowText::sentence("there is no motion \"", name, "\"");
    return false;
}

bool moment_of(std::string_view name, MotionSet::Moment& moment, xr_string& mistake)
{
    if (word_of(pose_names, name, moment.pose))
        return true;
    return place_of(name, moment.motion, mistake);
}

bool read_motion(std::string_view words, MotionSet::Motion& motion, xr_string& mistake)
{
    motion.gait = MonsterMovement::eVelocityParameterIdle;
    motion.prefix._set(RowText::next(words, ','));
    if (motion.prefix.empty())
    {
        mistake = "a motion begins with its name in the model";
        return false;
    }

    while (!words.empty())
    {
        const std::string_view word = RowText::next(words, ',');
        if (MotionSet::gait_of(word, motion.gait, motion.own_gait))
            continue;
        if (word == "fx"sv)
            motion.effects = true;
        else if (word == "optional"sv)
            motion.optional = true;
        else if (int number; Net::ReadNumber(word, number) && number >= 0 && number <= type_max<s8>)
            motion.number = s8(number);
        else if (!word_of(pose_names, word, motion.pose))
        {
            mistake = RowText::sentence("neither a gait nor a pose: \"", word, "\"");
            return false;
        }
    }
    return true;
}

// The more exact pass is looked at first: from a motion to a motion, from a motion to a pose, from a pose to a motion.
int exactness(const MotionSet::Pass& pass)
{
    return (pass.from.motion == eAnimUndefined ? 0 : 2) + (pass.to.motion == eAnimUndefined ? 0 : 1);
}
} // namespace

MotionSet::MotionSet() { m_actions.fill(eAnimUndefined); }

bool MotionSet::gait_of(std::string_view word, u32& speeds, shared_str& own)
{
    const auto known = std::ranges::find(gaits, word, &Gait::name);
    if (known == std::end(gaits) && !word.starts_with(own_gaits))
        return false;
    if (known != std::end(gaits))
    {
        speeds = known->speeds;
        own = nullptr;
    }
    else
        own._set(word);
    return true;
}

EMotionAnim MotionSet::place(std::string_view name)
{
    EMotionAnim place = eAnimUndefined;
    word_of(place_names, name, place);
    return place;
}

std::string_view MotionSet::name(EMotionAnim place) { return place < eAnimCount ? place_names[place] : "nothing"sv; }

RowText::Reading MotionSet::read(const RowText::Row& row, xr_string& mistake)
{
    const auto taken = [](bool read) { return read ? RowText::Reading::Taken : RowText::Reading::Mistaken; };

    const std::string_view words = row.words ? row.words : "";
    std::string_view what = row.name;
    if (what == "effects"sv)
        return taken(read_effects(words, mistake));
    if (what.find('.') == what.npos)
        return RowText::Reading::Foreign;

    const std::string_view kind = RowText::next(what, '.');
    if (kind == "motion"sv)
    {
        EMotionAnim place;
        return taken(place_of(what, place, mistake) && read_motions(place, words, mistake));
    }
    if (kind == "action"sv)
        return taken(read_action(what, words, mistake));
    if (kind == "replace"sv)
        return taken(read_replacement(what, words, mistake));
    if (kind == "pass"sv)
        return taken(read_pass(what, words, mistake));
    if (kind == "speed_up"sv)
        return taken(read_speed_up(what, words, mistake));
    return RowText::Reading::Foreign;
}

bool MotionSet::read_motions(EMotionAnim place, std::string_view words, xr_string& mistake)
{
    xr_vector<Motion> motions;
    if (words != RowText::off)
    {
        do
        {
            if (!read_motion(RowText::next(words, '|'), motions.emplace_back(), mistake))
                return false;
        } while (!words.empty());
    }
    m_motions[place] = std::move(motions);
    return true;
}

bool MotionSet::read_effects(std::string_view words, xr_string& mistake)
{
    SAnimItem::Effects effects;
    if (words != RowText::off)
    {
        for (shared_str* side : {&effects.front, &effects.back, &effects.left, &effects.right})
            side->_set(RowText::next(words, ','));
        if (effects.right.empty() || !words.empty())
        {
            mistake = "there are four effects: of a hit from the front, the back, the left and the right";
            return false;
        }
    }
    m_effects = effects;
    return true;
}

bool MotionSet::read_action(std::string_view action, std::string_view words, xr_string& mistake)
{
    EAction done;
    if (!word_of(action_names, action, done))
    {
        mistake = RowText::sentence("there is no action \"", action, "\"");
        return false;
    }

    EMotionAnim motion = eAnimUndefined;
    if (words != RowText::off && !place_of(words, motion, mistake))
        return false;
    m_actions[done] = motion;
    return true;
}

bool MotionSet::read_replacement(std::string_view what, std::string_view words, xr_string& mistake)
{
    Replacement replacement;
    const std::string_view when = RowText::next(what, '.');
    if (!word_of(when_names, when, replacement.when))
    {
        mistake = RowText::sentence("a motion is replaced when swoops, sits, glides, flies, falls, climbs, damaged, "
                                    "turn_left or turn_right, never \"", when, "\"");
        return false;
    }
    if (!place_of(what, replacement.from, mistake))
        return false;
    if (words != RowText::off && !place_of(words, replacement.to, mistake))
        return false;

    std::erase_if(m_replacements, [&replacement](const Replacement& other) {
        return other.when == replacement.when && other.from == replacement.from;
    });
    if (words != RowText::off)
        m_replacements.insert(
            std::ranges::upper_bound(m_replacements, replacement.when, {}, &Replacement::when), replacement);
    return true;
}

bool MotionSet::read_pass(std::string_view what, std::string_view words, xr_string& mistake)
{
    Pass pass{};
    if (!moment_of(RowText::next(what, '.'), pass.from, mistake) || !moment_of(what, pass.to, mistake))
        return false;

    const bool off = words == RowText::off;
    if (!off)
    {
        if (!place_of(RowText::next(words, ','), pass.by, mistake))
            return false;
        pass.chain = words == "chain"sv;
        if (!pass.chain && !words.empty())
        {
            mistake = RowText::sentence("a pass may only be followed by another one, \"chain\", never \"", words, "\"");
            return false;
        }
    }

    std::erase_if(m_passes, [&pass](const Pass& other) { return other.from == pass.from && other.to == pass.to; });
    if (!off)
        m_passes.insert(std::ranges::upper_bound(m_passes, exactness(pass), std::greater<>{}, exactness), pass);
    return true;
}

bool MotionSet::read_speed_up(std::string_view to, std::string_view words, xr_string& mistake)
{
    SpeedUp speed_up;
    if (!place_of(to, speed_up.to, mistake))
        return false;
    if (words == RowText::off)
    {
        std::erase_if(m_speed_ups, [&speed_up](const SpeedUp& other) { return other.to == speed_up.to; });
        return true;
    }
    if (!place_of(words, speed_up.from, mistake))
        return false;

    const auto known = std::ranges::find(m_speed_ups, speed_up.to, &SpeedUp::to);
    if (known == m_speed_ups.end())
        m_speed_ups.push_back(speed_up);
    else
        *known = speed_up;
    return true;
}
