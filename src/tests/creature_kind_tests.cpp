// Copyright (c) 2026 Grizzly
// Released under the MIT licence, see License.txt
//
// What a creature is, as rows (src/xrGame/ai/monsters/creature_kind.h): the ones of the engine are read whole, and what
// they lead to is there to be played.
#include "Common/Common.hpp"
#include "xrEngine/stdafx.h"

#include "xrGame/ai/monsters/creature_rows.h"
#include "xrGame/ai/monsters/motion_set.h"
#include "xrGame/ai/monsters/monster_velocity_space.h"

#include "check.h"

#include <string>

namespace
{
// Of every row that is not taken a line: its name and the mistake.
std::string mistakes(MotionSet& set, std::span<const RowText::Row> rows)
{
    std::string text;
    for (const RowText::Row& row : rows)
    {
        xr_string mistake;
        if (set.read(row, mistake) != RowText::Reading::Taken)
            text.append(row.name).append(": ").append(mistake.c_str()).append("\n");
    }
    return text;
}

MotionSet set_of(std::initializer_list<RowText::Row> rows)
{
    MotionSet set;
    const std::string wrong = mistakes(set, {rows.begin(), rows.size()});
    CHECK(wrong.empty(), "%s", wrong.c_str());
    return set;
}
} // namespace

TEST(creature_kind, the_motions_of_every_species_are_read)
{
    for (const CreatureRows::Species& species : CreatureRows::all())
    {
        MotionSet set;
        const std::string wrong = mistakes(set, species.rows);
        CHECK(wrong.empty(), "%s: %s", species.name.data(), wrong.c_str());

        const auto played = [&](EMotionAnim place, const char* where) {
            CHECK(!set.motions(place).empty(), "%s: nothing is played at %s (%s)", species.name.data(),
                MotionSet::name(place).data(), where);
        };
        played(eAnimStandIdle, "an action without a motion");
        for (u32 action = 0; action < MotionSet::action_count; ++action)
        {
            if (set.of(EAction(action)) != eAnimUndefined)
                played(set.of(EAction(action)), "an action");
        }
        for (const MotionSet::Replacement& replacement : set.replacements())
        {
            played(replacement.from, "a replacement");
            played(replacement.to, "a replacement");
        }
        for (const MotionSet::Pass& pass : set.passes())
            played(pass.by, "a pass");
        for (const MotionSet::SpeedUp& pair : set.speed_ups())
        {
            played(pair.from, "speeding up");
            played(pair.to, "speeding up");
        }
    }
}

TEST(creature_kind, a_motion_is_its_name_and_words_in_any_order)
{
    const MotionSet set = set_of({
        {"effects", "a, b, c, d"},
        {"motion.stand_idle", "idle_"},
        {"motion.die", "dead_, lying, 0, fx, still"},
        {"motion.attack", "bite_, Velocity_Bite, optional | hit_, turn"},
    });

    const std::span<const MotionSet::Motion> idle = set.motions(eAnimStandIdle);
    CHECK(idle.size() == 1);
    CHECK(idle[0].gait == MonsterMovement::eVelocityParameterIdle && idle[0].pose == PS_STAND && idle[0].number == -1);
    CHECK(!idle[0].effects && !idle[0].optional && idle[0].own_gait.empty());

    const std::span<const MotionSet::Motion> die = set.motions(eAnimDie);
    CHECK(die.size() == 1 && die[0].pose == PS_LIE && die[0].number == 0 && die[0].effects);
    CHECK(!xr_strcmp(set.effects().front.c_str(), "a") && !xr_strcmp(set.effects().right.c_str(), "d"));

    const std::span<const MotionSet::Motion> attack = set.motions(eAnimAttack);
    CHECK(attack.size() == 2);
    CHECK(attack[0].optional && !xr_strcmp(attack[0].own_gait.c_str(), "Velocity_Bite"));
    CHECK(!attack[1].optional && attack[1].gait == MonsterMovement::eVelocityParameterStand);
}

TEST(creature_kind, the_exact_pass_is_tried_first_whatever_the_order)
{
    const MotionSet set = set_of({
        {"pass.standing.lying", "stand_lie_down"},
        {"pass.standing.sleep", "stand_lie_down, chain"},
        {"pass.stand_lie_down.sleep", "lie_to_sleep"},
        {"pass.eat.lying", "lie_to_sleep"},
        {"replace.turn_left.run", "run_turn_left"},
        {"replace.damaged.run", "run_damaged"},
    });

    const std::span<const MotionSet::Pass> passes = set.passes();
    CHECK(passes.size() == 4);
    CHECK(passes[0].from.motion == eAnimStandLieDown && passes[0].to.motion == eAnimSleep && !passes[0].chain);
    CHECK(passes[1].from.motion == eAnimEat && passes[1].to.motion == eAnimUndefined);
    CHECK(passes[2].to.motion == eAnimSleep && passes[2].chain);
    CHECK(passes[3].from.fits(eAnimRun, PS_STAND) && passes[3].to.fits(eAnimEat, PS_LIE));

    CHECK(set.replacements().size() == 2);
    CHECK(set.replacements()[0].when == MotionSet::When::Damaged);
}

TEST(creature_kind, a_later_row_changes_or_removes_the_earlier)
{
    MotionSet set = set_of({
        {"motion.run", "run_, run"},
        {"motion.eat", "eat_"},
        {"action.rest", "eat"},
        {"pass.standing.sitting", "stand_sit_down"},
        {"speed_up.run", "walk_fwd"},
        {"speed_up.run_damaged", "walk_damaged"},
    });
    const RowText::Row changes[] = {
        {"motion.run", "gallop_, run"},
        {"motion.eat", "off"},
        {"action.rest", "off"},
        {"pass.standing.sitting", "off"},
        {"speed_up.run", "steal"},
        {"speed_up.run_damaged", "off"},
    };
    CHECK(mistakes(set, changes).empty());

    CHECK(set.motions(eAnimRun).size() == 1 && !xr_strcmp(set.motions(eAnimRun)[0].prefix.c_str(), "gallop_"));
    CHECK(set.motions(eAnimEat).empty());
    CHECK(set.of(ACT_REST) == eAnimUndefined);
    CHECK(set.passes().empty());
    CHECK(set.speed_ups().size() == 1 && set.speed_ups()[0].from == eAnimSteal);
}

TEST(creature_kind, a_mistake_changes_nothing_and_says_what_it_is)
{
    MotionSet set = set_of({{"motion.run", "run_, run"}});
    const RowText::Row wrong[] = {
        {"motion.run", "run_, galloping"},
        {"motion.flying", "fly_"},
        {"effects", "a, b"},
        {"replace.sad.run", "run_damaged"},
        {"pass.standing.lying", "stand_lie_down, twice"},
    };
    for (const RowText::Row& row : wrong)
    {
        xr_string mistake;
        CHECK(set.read(row, mistake) == RowText::Reading::Mistaken, "%s", row.name);
        CHECK(!mistake.empty(), "%s", row.name);
    }
    const std::span<const MotionSet::Motion> run = set.motions(eAnimRun);
    CHECK(run.size() == 1 && run[0].gait == MonsterMovement::eVelocityParameterRunNormal);
    CHECK(set.replacements().empty() && set.passes().empty());

    xr_string mistake;
    CHECK(set.read({"colour", "red"}, mistake) == RowText::Reading::Foreign);
}
