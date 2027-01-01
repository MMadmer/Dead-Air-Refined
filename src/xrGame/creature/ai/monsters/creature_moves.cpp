// Copyright (c) 2026 Grizzly
// Released under the MIT licence, see License.txt
#include "StdAfx.h"

#include "creature/ai/monsters/creature_moves.h"
#include "creature/ai/monsters/motion_set.h"
#include "xrNet/Text.h"

using namespace std::string_view_literals;

namespace
{
struct KnownEvent
{
    std::string_view name;
    u32 asked_by;
};

// By CreatureMoves::Event.
constexpr KnownEvent known_events[] = {
    {"drag_corpse", ASP_DRAG_CORPSE},
    {"check_corpse", ASP_CHECK_CORPSE},
    {"back_attack", ASP_BACK_ATTACK},
    {"psi_attack", ASP_PSI_ATTACK},
    {"threaten", ASP_THREATEN},
    {"scared", ASP_STAND_SCARED},
    {"smelling", ASP_MOVE_SMELLING},
};
static_assert(std::size(known_events) == size_t(CreatureMoves::Event::Count));

void motion_with_gait(std::string_view words, shared_str& motion, CreatureMoves::Gait& gait, bool& known_gait)
{
    gait = {};
    motion._set(RowText::next(words, ','));
    known_gait = words.empty() || MotionSet::gait_of(words, gait.speeds, gait.own);
}

// "<motion>[ > <the one after it>]"
void motion_and_then(std::string_view words, shared_str& motion, shared_str& then)
{
    motion._set(RowText::next(words, '>'));
    then._set(words);
}
} // namespace

u32 CreatureMoves::asked_by(Event event) { return known_events[size_t(event)].asked_by; }

void CreatureMoves::keep_playable(const std::function<bool(const shared_str&)>& has)
{
    const auto lacks = [&](const shared_str& motion) { return !motion.empty() && !has(motion); };

    if (lacks(jump.fly))
        jump = {};
    for (shared_str* const motion : {&jump.prepare, &jump.prepare_running, &jump.land})
        if (lacks(*motion))
            *motion = nullptr;

    std::erase_if(turn_jumps, [&](const TurnJump& turn) {
        return lacks(turn.left) || lacks(turn.left_then) || lacks(turn.right) || lacks(turn.right_then);
    });
    if (lacks(threat.motion))
        threat = {};
    std::erase_if(run_attacks, lacks);
}

RowText::Reading CreatureMoves::read(const RowText::Row& row, xr_string& mistake)
{
    const auto taken = [](bool read) { return read ? RowText::Reading::Taken : RowText::Reading::Mistaken; };

    const std::string_view words = row.words ? row.words : "";
    std::string_view what = row.name;
    if (what == "run_attack"sv)
        return taken(read_run_attack(words, mistake));
    if (what == "threaten"sv)
        return taken(read_threat(words, mistake));
    if (what.find('.') == what.npos)
        return RowText::Reading::Foreign;

    const std::string_view kind = RowText::next(what, '.');
    if (kind == "jump"sv)
        return taken(read_jump(what, words, mistake));
    if (kind == "turn_jump"sv)
        return taken(read_turn_jump(what, words, mistake));
    if (kind == "on"sv)
        return taken(read_reaction(what, words, mistake));
    return RowText::Reading::Foreign;
}

bool CreatureMoves::read_jump(std::string_view what, std::string_view words, xr_string& mistake)
{
    bool* const switched = what == "on_order"sv ? &jump.on_order :
        what == "runs_on"sv                     ? &jump.runs_on :
        what == "led"sv                         ? &jump.led :
                                                  nullptr;
    if (switched)
        return RowText::switched(words, *switched, mistake);

    const bool off = words == RowText::off;
    if (off)
        words = {};

    bool known_gait = true;
    if (what == "prepare"sv)
        jump.prepare._set(words);
    else if (what == "prepare_running"sv)
        motion_with_gait(words, jump.prepare_running, jump.prepare_gait, known_gait);
    else if (what == "fly"sv)
        jump.fly._set(words);
    else if (what == "land"sv)
        motion_with_gait(words, jump.land, jump.land_gait, known_gait);
    else if (what == "up_at"sv)
    {
        jump.up_at = flt_max;
        if (!off && !Net::ReadNumber(words, jump.up_at))
        {
            mistake = "a height in metres is wanted";
            return false;
        }
    }
    else
    {
        mistake = RowText::sentence("a jump has no \"", what, "\"");
        return false;
    }

    if (!known_gait)
        mistake = "after the motion stands a gait or a key of the section, Velocity_...";
    return known_gait;
}

bool CreatureMoves::read_turn_jump(std::string_view name, std::string_view words, xr_string& mistake)
{
    TurnJump turn;
    turn.name._set(name);
    const bool off = words == RowText::off;
    if (!off)
    {
        motion_and_then(RowText::next(words, ','), turn.left, turn.left_then);
        motion_and_then(RowText::next(words, ','), turn.right, turn.right_then);

        float degrees;
        if (turn.right.empty() || !Net::ReadNumber(RowText::next(words, ','), degrees))
        {
            mistake = "a jump with a turn is a motion to the left, one to the right and the degrees it turns by";
            return false;
        }
        turn.angle = deg2rad(degrees);

        while (!words.empty())
        {
            const std::string_view word = RowText::next(words, ',');
            if (word == "stops_at_once"sv)
                turn.stops_at_once = true;
            else if (word == "once"sv)
                turn.once = true;
            else
            {
                mistake = RowText::sentence("neither \"stops_at_once\" nor \"once\": \"", word, "\"");
                return false;
            }
        }
    }

    const auto known = std::ranges::find(turn_jumps, turn.name, &TurnJump::name);
    if (known != turn_jumps.end())
        turn_jumps.erase(known);
    if (!off)
        turn_jumps.insert(std::ranges::upper_bound(turn_jumps, turn.angle, {}, &TurnJump::angle), turn);
    return true;
}

bool CreatureMoves::read_run_attack(std::string_view words, xr_string& mistake)
{
    xr_vector<shared_str> read;
    if (words != RowText::off)
    {
        do
        {
            const std::string_view motion = RowText::next(words, ',');
            if (motion.empty())
            {
                mistake = "a strike on the run is a motion of the model, or several of them";
                return false;
            }
            read.emplace_back()._set(motion);
        } while (!words.empty());
    }
    run_attacks = std::move(read);
    return true;
}

bool CreatureMoves::read_threat(std::string_view words, xr_string& mistake)
{
    Threat read;
    if (words != RowText::off)
    {
        read.motion._set(RowText::next(words, ','));
        if (read.motion.empty() || !Net::ReadNumber(RowText::next(words, ','), read.tells_at))
        {
            mistake = "a threat is a motion and the seconds until it tells";
            return false;
        }
        if (!words.empty() && (!Net::ReadNumber(words, read.chance) || read.chance < 0 || read.chance > 100))
        {
            mistake = RowText::sentence("the chance is given in percent, not \"", words, "\"");
            return false;
        }
    }
    threat = read;
    return true;
}

bool CreatureMoves::read_reaction(std::string_view event, std::string_view words, xr_string& mistake)
{
    const auto known = std::ranges::find(known_events, event, &KnownEvent::name);
    if (known == std::end(known_events))
    {
        mistake = RowText::sentence("there is no event \"", event, "\"");
        return false;
    }

    Reaction read;
    if (words != RowText::off)
    {
        // The reader of a config leaves no space between the two words.
        constexpr std::string_view once = "once", hold = "hold";
        read.once = words.starts_with(once);
        if (!read.once && !words.starts_with(hold))
        {
            mistake = RowText::sentence("a motion is played \"once\" or on \"hold\", never \"", words, "\"");
            return false;
        }
        words = Net::Trim(words.substr(read.once ? once.size() : hold.size()));
        const std::string_view place = RowText::next(words, ',');
        read.motion = MotionSet::place(place);
        if (read.motion == eAnimUndefined)
        {
            mistake = RowText::sentence("there is no motion \"", place, "\"");
            return false;
        }
        read.last = words == "last"sv;
        if (!read.last && !words.empty())
        {
            mistake = RowText::sentence("after the motion stands only \"last\", never \"", words, "\"");
            return false;
        }
    }
    reactions[known - std::begin(known_events)] = read;
    return true;
}
