// Copyright (c) 2026 Grizzly
// Released under the MIT licence, see License.txt
//
// What a creature is, as rows (src/xrGame/creature/ai/monsters/creature_kind.h): the ones of the engine are read whole, and what
// they lead to is there to be played.
#include "Common/Common.hpp"
#include "xrEngine/stdafx.h"

#include "xrGame/creature/ai/monsters/creature_kind.h"
#include "xrGame/creature/ai/monsters/creature_rows.h"
#include "xrGame/base/ai/monsters/monster_velocity_space.h"

#include "check.h"

#include <algorithm>
#include <string>

namespace
{
// Of every row that is not taken a line: its name and the mistake.
template <class Rows>
std::string mistakes(Rows& read, std::span<const RowText::Row> rows)
{
    std::string text;
    for (const RowText::Row& row : rows)
    {
        xr_string mistake;
        if (read.read(row, mistake) != RowText::Reading::Taken)
            text.append(row.name).append(": ").append(mistake.c_str()).append("\n");
    }
    return text;
}

// A species as its rows alone, with no config over them.
struct Species
{
    MotionSet motions;
    CreatureMoves moves;
    CreatureTraits traits;

    explicit Species(std::string_view name)
    {
        const CreatureRows::Species* const species = CreatureRows::find(name);
        CHECK(species, "%s", name.data());
        if (!species)
            return;
        if (!species->like.empty())
            *this = Species(species->like);
        const std::string wrong = mistakes(*this, species->rows);
        CHECK(wrong.empty(), "%s: %s", name.data(), wrong.c_str());
    }

    RowText::Reading read(const RowText::Row& row, xr_string& mistake)
    {
        RowText::Reading reading = motions.read(row, mistake);
        if (reading == RowText::Reading::Foreign)
            reading = moves.read(row, mistake);
        if (reading == RowText::Reading::Foreign)
            reading = traits.read(row, mistake);
        return reading;
    }

    bool has(std::string_view part) const
    {
        return std::ranges::find(traits.parts, part, &CreatureParts::Kind::name) != traits.parts.end();
    }
};

// The settings of one test, those of the game while it lives.
class CreatureSettings
{
public:
    explicit CreatureSettings(std::string text)
        : m_text(std::move(text)), m_reader(m_text.data(), m_text.size()), m_ini(&m_reader), m_before(pSettings)
    {
        pSettings = &m_ini;
    }
    ~CreatureSettings() { pSettings = m_before; }

private:
    std::string m_text;
    IReader m_reader;
    CInifile m_ini;
    const CInifile* m_before;
};

bool same(const shared_str& motion, pcstr name) { return !motion.empty() && !xr_strcmp(motion.c_str(), name); }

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
        const Species whole(species.name);
        const MotionSet& set = whole.motions;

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
        for (const CreatureMoves::Reaction& reaction : whole.moves.reactions)
        {
            if (reaction.motion != eAnimUndefined)
                played(reaction.motion, "an event");
        }
    }
}

TEST(creature_kind, every_species_has_a_mind_and_what_the_mind_needs)
{
    for (const CreatureRows::Species& species : CreatureRows::all())
    {
        const Species whole(species.name);
        const pcstr name = species.name.data();
        CHECK(!whole.traits.mind.empty(), "%s", name);
        CHECK(!same(whole.traits.mind, "dog") || whole.has("pack_scenes"), "%s", name);
        CHECK(!same(whole.traits.mind, "bloodsucker") || whole.has("vampirism"), "%s", name);
        CHECK(!same(whole.traits.mind, "psy_dog") || whole.has("phantoms"), "%s", name);
        CHECK(!same(whole.traits.mind, "chimera") || !whole.moves.jump.fly.empty(), "%s", name);
        CHECK(whole.traits.sight && whole.traits.hearing && whole.traits.scent, "%s", name);
    }
}

TEST(creature_kind, a_bloodsucker_is_a_preset_of_parts)
{
    const Species bloodsucker("bloodsucker");
    const auto& parts = bloodsucker.traits.parts;
    for (const std::string_view name : {"vampirism", "alien_view", "carry_off", "critical_blows", "veil"})
        CHECK(std::ranges::find(parts, name, &CreatureParts::Kind::name) != parts.end(), "%s", name.data());
    // The veil changes the model the others have found their motions in.
    CHECK(!parts.empty() && parts.back()->name == "veil");
    CHECK(bloodsucker.traits.remembers == 40000 && Species("boar").traits.remembers == 20000);
    CHECK(bloodsucker.moves.jump.on_order && bloodsucker.moves.jump.fly.empty());
}

TEST(creature_kind, a_burer_is_a_preset_of_parts)
{
    const Species burer("burer");
    for (const std::string_view name : {"shield", "gravi_wave", "telekinesis", "disarm"})
        CHECK(burer.has(name), "%s", name.data());
}

TEST(creature_kind, a_controller_is_a_preset_of_parts)
{
    const Species controller("controller");
    for (const std::string_view name : {"mind_control", "friends", "psy_grip", "exhausting_blows"})
        CHECK(controller.has(name), "%s", name.data());
}

TEST(creature_kind, a_poltergeist_is_a_preset_of_parts)
{
    const Species poltergeist("poltergeist");
    for (const std::string_view name : {"unseen", "detection", "glow", "flying_things"})
        CHECK(poltergeist.has(name), "%s", name.data());
    CHECK(!poltergeist.has("flames") && !poltergeist.traits.unseen_corpse);

    const Species flamer("poltergeist_flamer");
    for (const std::string_view name : {"unseen", "detection", "glow", "flames"})
        CHECK(flamer.has(name), "%s", name.data());
    CHECK(!flamer.has("flying_things") && flamer.traits.unseen_corpse);
}

TEST(creature_kind, a_section_says_which_poltergeist_it_is)
{
    const CreatureSettings settings(R"([test_flamer]
type = flamer

[test_thrower]
type = tele

[test_flaming_snork]
creature = poltergeist
type = flamer
)");
    const auto throws = [](const CreatureKind& kind) {
        const auto& parts = kind.traits.parts;
        return std::ranges::find(parts, "flying_things", &CreatureParts::Kind::name) != parts.end();
    };
    CHECK(!throws(CreatureKind("poltergeist", "test_flamer")) && throws(CreatureKind("poltergeist", "test_thrower")));
    CHECK(!throws(CreatureKind("snork", "test_flaming_snork")));
}

TEST(creature_kind, a_copy_of_a_psy_dog_is_a_dog_that_leaves_no_tracks)
{
    const Species copy("psy_dog_phantom");
    CHECK(copy.has("phantom") && !copy.has("phantoms"));
    CHECK(same(copy.traits.mind, "pseudodog") && !copy.moves.jump.fly.empty());
    CHECK(copy.traits.snow && copy.traits.snow->skip);
}

TEST(creature_kind, a_species_is_like_another_but_for_its_rows)
{
    const Species dog("pseudodog");
    const Species psy_dog("psy_dog");
    CHECK(same(dog.traits.mind, "pseudodog") && same(psy_dog.traits.mind, "psy_dog"));
    CHECK(psy_dog.traits.drags_corpses && same(psy_dog.moves.jump.fly, "run_jamp_1"));
}

TEST(creature_kind, the_moves_of_a_creature_are_rows)
{
    CreatureMoves moves;
    const RowText::Row rows[] = {
        {"jump.prepare_running", "gather, run"},
        {"jump.fly", "fly_1"},
        {"jump.land", "land_1, Velocity_Land"},
        {"jump.up_at", "1.5"},
        {"jump.led", "on"},
        {"turn_jump.back", "l0 > l1, r0, 180, once"},
        {"run_attack", "charge_0, charge_1"},
        {"threaten", "roar_0, 0.5, 30"},
        {"on.scared", "hold look_around, last"},
        {"on.check_corpse", "once check_corpse"},
    };
    CHECK(mistakes(moves, rows).empty());

    CHECK(same(moves.jump.prepare_running, "gather") && moves.jump.prepare.empty());
    CHECK(moves.jump.prepare_gait.speeds == MonsterMovement::eVelocityParameterRunNormal);
    CHECK(same(moves.jump.land_gait.own, "Velocity_Land"));
    CHECK(moves.jump.up_at == 1.5f && moves.jump.led && !moves.jump.on_order);

    CHECK(moves.turn_jumps.size() == 1);
    const CreatureMoves::TurnJump& turn = moves.turn_jumps[0];
    CHECK(same(turn.left, "l0") && same(turn.left_then, "l1") && same(turn.right, "r0") && turn.right_then.empty());
    CHECK(turn.angle == deg2rad(180.f) && turn.once && !turn.stops_at_once);

    CHECK(moves.run_attacks.size() == 2);
    CHECK(same(moves.run_attacks[0], "charge_0") && same(moves.run_attacks[1], "charge_1"));
    CHECK(same(moves.threat.motion, "roar_0") && moves.threat.tells_at == 0.5f && moves.threat.chance == 30);

    const CreatureMoves::Reaction& scared = moves.reactions[size_t(CreatureMoves::Event::Scared)];
    const CreatureMoves::Reaction& corpse = moves.reactions[size_t(CreatureMoves::Event::CheckCorpse)];
    CHECK(scared.motion == eAnimLookAround && !scared.once && scared.last);
    CHECK(corpse.motion == eAnimCheckCorpse && corpse.once && !corpse.last);

    const RowText::Row off[] = {
        {"jump.fly", "off"},
        {"turn_jump.back", "off"},
        {"run_attack", "off"},
        {"threaten", "off"},
        {"on.scared", "off"},
    };
    CHECK(mistakes(moves, off).empty());
    CHECK(moves.jump.fly.empty() && moves.turn_jumps.empty() && moves.run_attacks.empty() && moves.threat.motion.empty());
    CHECK(moves.reactions[size_t(CreatureMoves::Event::Scared)].motion == eAnimUndefined);
}

TEST(creature_kind, a_move_whose_motion_the_model_lacks_is_not_made)
{
    CreatureMoves whole;
    const RowText::Row rows[] = {
        {"jump.prepare", "gather"},
        {"jump.fly", "fly"},
        {"jump.land", "land"},
        {"turn_jump.quarter", "l0 > l1, r0 > r1, 90"},
        {"turn_jump.back", "l0, r0, 180, once"},
        {"run_attack", "charge_0, charge_1"},
        {"threaten", "roar, 0.5"},
    };
    CHECK(mistakes(whole, rows).empty());

    const auto without = [&](std::initializer_list<std::string_view> lacking) {
        CreatureMoves moves = whole;
        moves.keep_playable(
            [&](const shared_str& motion) { return std::ranges::find(lacking, motion.c_str()) == lacking.end(); });
        return moves;
    };

    const CreatureMoves all = without({});
    CHECK(same(all.jump.fly, "fly") && all.turn_jumps.size() == 2 && all.run_attacks.size() == 2);
    CHECK(same(all.threat.motion, "roar"));

    const CreatureMoves some = without({"gather", "r1", "charge_0"});
    CHECK(same(some.jump.fly, "fly") && some.jump.prepare.empty() && same(some.jump.land, "land"));
    CHECK(some.turn_jumps.size() == 1 && same(some.turn_jumps[0].name, "back"));
    CHECK(some.run_attacks.size() == 1 && same(some.run_attacks[0], "charge_1"));

    const CreatureMoves none = without({"fly", "l0", "charge_0", "charge_1", "roar"});
    CHECK(none.jump.fly.empty() && none.jump.land.empty() && none.turn_jumps.empty());
    CHECK(none.run_attacks.empty() && none.threat.motion.empty());
}

TEST(creature_kind, a_creature_moves_by_the_drives_it_names)
{
    const auto drives = [](const CreatureTraits& traits) {
        std::string names;
        for (const CreatureDrives::Kind* const drive : traits.drives)
            names.append(names.empty() ? "" : " ").append(drive->name);
        return names;
    };

    for (const CreatureRows::Species& species : CreatureRows::all())
    {
        const std::string own = drives(Species(species.name).traits);
        const std::string_view expected = species.name.starts_with("poltergeist") ? "hover" : "walk";
        CHECK(own == expected, "%s: %s", species.name.data(), own.c_str());
    }

    CreatureTraits traits;
    CHECK(drives(traits) == "walk");
    const RowText::Row both[] = {{"drive", "walk, hover, walk"}};
    CHECK(mistakes(traits, both).empty());
    CHECK(drives(traits) == "walk hover");
    const RowText::Row one[] = {{"drive", "hover"}};
    CHECK(mistakes(traits, one).empty());
    CHECK(drives(traits) == "hover");
    const RowText::Row climbs[] = {{"drive", "climb"}};
    CHECK(mistakes(traits, climbs).empty());
    CHECK(drives(traits) == "climb");
    const RowText::Row wings[] = {{"drive", "walk, fly"}, {"part.wings", "on"}, {"part.swoop", "on"}};
    CHECK(mistakes(traits, wings).empty());
    CHECK(drives(traits) == "walk fly");
}

TEST(creature_kind, a_mistake_in_a_move_or_a_habit_changes_nothing)
{
    const RowText::Row wrong[] = {
        {"jump.sideways", "on"},
        {"jump.led", "maybe"},
        {"jump.up_at", "high"},
        {"turn_jump.back", "l0, r0"},
        {"threaten", "roar_0, 0.5, 130"},
        {"on.birthday", "once eat"},
        {"on.scared", "twice look_around"},
        {"mind", "philosopher"},
        {"part.antlers", "on"},
        {"drive", "walk, teleport"},
        {"drive", ""},
        {"sense.sight", "sharp"},
        {"repath", "soon"},
        {"remembers", "long"},
        {"strength", "-1"},
        {"snow", "0.2, 0.4"},
    };
    Species boar("boar");
    for (const RowText::Row& row : wrong)
    {
        xr_string mistake;
        CHECK(boar.read(row, mistake) == RowText::Reading::Mistaken, "%s", row.name);
        CHECK(!mistake.empty(), "%s", row.name);
    }
    CHECK(same(boar.traits.mind, "boar") && boar.traits.sight && boar.traits.parts.empty());
    CHECK(boar.moves.turn_jumps.size() == 1 && boar.moves.threat.motion.empty() && boar.traits.repath == 20.f);
}

TEST(creature_kind, a_config_makes_a_creature_of_the_parts_there_are)
{
    const CreatureSettings settings(R"([test_hound]
creature = test_hound_kind

[test_hound_kind]
like = test_beast_kind
mind = dog
part.pack_scenes = on
part.fake_death = off

[test_beast_kind]
like = pseudodog
mind = tushkano
motion.run = gallop_, run
part.heavy_step = on
part.fake_death = on
sense.hearing = off

[creature_boar]
run_attack = charge_0

[test_boar]
health = 100

[test_other]
creature = snork
)");
    const CreatureKind hound("cat", "test_hound");
    const auto has = [&](std::string_view part) {
        return std::ranges::find(hound.traits.parts, part, &CreatureParts::Kind::name) != hound.traits.parts.end();
    };
    CHECK(same(hound.traits.mind, "dog") && !hound.traits.hearing && hound.traits.sight);
    CHECK(has("pack_scenes") && has("heavy_step") && !has("fake_death") && hound.traits.parts.size() == 2);
    CHECK(same(hound.motions.motions(eAnimRun)[0].prefix, "gallop_"));
    CHECK(same(hound.moves.jump.fly, "run_jamp_1") && hound.traits.drags_corpses);

    const CreatureKind boar("boar", "test_boar");
    CHECK(boar.moves.run_attacks.size() == 1 && boar.moves.turn_jumps.size() == 1 && same(boar.traits.mind, "boar"));

    // Of its class nothing is left.
    const CreatureKind other("boar", "test_other");
    CHECK(same(other.traits.mind, "snork") && other.moves.run_attacks.empty() && other.moves.turn_jumps.empty());
}

TEST(creature_kind, what_others_make_of_a_creature_is_its_own_to_say)
{
    CreatureTraits traits;
    CHECK(!traits.strength && !traits.snow);
    const RowText::Row rows[] = {{"strength", "2.5"}, {"snow", "0.2, 0.4, 0.5, 0.6, 700"}};
    CHECK(mistakes(traits, rows).empty());
    CHECK(traits.strength == 2.5f);
    CHECK(traits.snow && traits.snow->foot_r == 0.2f && traits.snow->belly == 0.5f && traits.snow->pack == 700.f);

    const RowText::Row shorter[] = {{"snow", "0.1, 0.3, 0.4"}};
    CHECK(mistakes(traits, shorter).empty());
    CHECK(traits.snow->sink == SnowProfile::usual().sink && traits.snow->pack == SnowProfile::usual().pack);
    const RowText::Row none[] = {{"snow", "none"}};
    CHECK(mistakes(traits, none).empty() && traits.snow->skip);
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
        {"replace.flies.run", "misc_action_00"},
        {"replace.glides.run", "misc_action_01"},
        {"replace.climbs.run", "steal"},
        {"replace.falls.stand_idle", "jump_glide"},
    });

    const std::span<const MotionSet::Pass> passes = set.passes();
    CHECK(passes.size() == 4);
    CHECK(passes[0].from.motion == eAnimStandLieDown && passes[0].to.motion == eAnimSleep && !passes[0].chain);
    CHECK(passes[1].from.motion == eAnimEat && passes[1].to.motion == eAnimUndefined);
    CHECK(passes[2].to.motion == eAnimSleep && passes[2].chain);
    CHECK(passes[3].from.fits(eAnimRun, PS_STAND) && passes[3].to.fits(eAnimEat, PS_LIE));

    // Whoever glides flies too, and hurt he may be in the air as well.
    CHECK(set.replacements().size() == 6);
    CHECK(set.replacements()[0].when == MotionSet::When::Glides);
    CHECK(set.replacements()[1].when == MotionSet::When::Flies);
    CHECK(set.replacements()[2].when == MotionSet::When::Falls);
    CHECK(set.replacements()[3].when == MotionSet::When::Climbs);
    CHECK(set.replacements()[4].when == MotionSet::When::Damaged);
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
