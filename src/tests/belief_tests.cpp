// Copyright (c) 2026 Grizzly
// Released under the MIT licence, see License.txt
//
// What a creature takes to be so (src/xrGame/creature/ai/perception/beliefs.h): which of two estimates is kept and how one ages.
#include "Common/Common.hpp"
#include "xrEngine/stdafx.h"

#include "xrGame/creature/ai/perception/beliefs.h"

#include "check.h"

#include <initializer_list>

using namespace Perception;

namespace
{
// People: an estimate gets half a metre worse a second up to twelve metres. Mutants: the newest word counts.
constexpr BeliefRules careful{3, 2000, .5f, 12.f};
constexpr BeliefRules newest{u32(-1), 1000, 1.f, flt_max};

Estimate word(u16 target, Source source, const Fvector& pos, float err, u32 time)
{
    Estimate estimate;
    estimate.target = target;
    estimate.source = source;
    estimate.pos = pos;
    estimate.err = err;
    estimate.t_observed = time;
    return estimate;
}
} // namespace

TEST(belief, an_estimate_ages_up_to_the_cap)
{
    const Estimate heard = word(1, Source::heard_shot, {0.f, 0.f, 0.f}, 4.f, 1000);
    CHECK_NEAR(error_at(heard, 1000, careful), 4.f, 1e-5f);
    CHECK_NEAR(error_at(heard, 5000, careful), 6.f, 1e-5f);
    CHECK_NEAR(error_at(heard, 500000, careful), 12.f, 1e-5f);
    CHECK_NEAR(error_at(heard, 500, careful), 4.f, 1e-5f, "a time before the observation adds nothing");
    const Estimate vague = word(1, Source::heard_shot, {0.f, 0.f, 0.f}, 20.f, 1000);
    CHECK_NEAR(error_at(vague, 9000, careful), 20.f, 1e-5f, "one worse than the cap stays as it is");
}

TEST(belief, the_more_precise_word_is_kept)
{
    Beliefs beliefs;
    CHECK(beliefs.take(word(1, Source::heard_shot, {1.f, 0.f, 0.f}, 4.f, 1000), true, 1000, 0, careful).taken);
    CHECK(!beliefs.take(word(1, Source::heard_step, {2.f, 0.f, 0.f}, 5.f, 2000), false, 2000, 0, careful).taken);
    CHECK_NEAR(beliefs.find(1)->e.pos.x, 1.f, 0.f);
    CHECK(!beliefs.find(1)->enemy, "whether it is an enemy is told by every word");
    CHECK(beliefs.take(word(1, Source::heard_step, {2.f, 0.f, 0.f}, 5.f, 4000), true, 4000, 0, careful).taken,
        "what is held has aged past it");
    CHECK(beliefs.size() == 1);
}

TEST(belief, the_own_eyes_are_always_believed)
{
    Beliefs beliefs;
    beliefs.take(word(1, Source::seen, {0.f, 0.f, 0.f}, 0.f, 1000), true, 1000, 0, careful);
    CHECK(!beliefs.take(word(1, Source::script, {9.f, 0.f, 0.f}, 0.f, 1000), true, 1000, 0, careful).taken,
        "a word as good as a sighting does not replace it");
    CHECK(beliefs.take(word(1, Source::script, {9.f, 0.f, 0.f}, 0.f, 1500), true, 1500, 0, careful).taken);
    CHECK(beliefs.find(1)->t_seen_own == 1000, "when it was seen is not forgotten");
    CHECK(beliefs.take(word(1, Source::seen, {3.f, 0.f, 0.f}, 0.f, 1600), true, 1600, 0, careful).taken);
    CHECK_NEAR(beliefs.find(1)->e.pos.x, 3.f, 0.f);
}

TEST(belief, who_leaves_the_sight_goes_on_for_a_while)
{
    Beliefs beliefs;
    CHECK(beliefs.take(word(1, Source::seen, {0.f, 0.f, 0.f}, 0.f, 1000), true, 1000, 0, careful).acquired);
    CHECK(!beliefs.take(word(1, Source::seen, {1.f, 2.f, 0.f}, 0.f, 1500), true, 1500, 0, careful).acquired);
    const Belief& belief = *beliefs.find(1);
    CHECK_NEAR(belief.vel.x, 1.f, 1e-5f, "half of the two metres a second it was seen to do");
    CHECK(belief.vel.y == 0.f);
    CHECK_NEAR(place_at(belief, 2500, 5000).x, 2.f, 1e-5f);
    CHECK_NEAR(place_at(belief, 60000, 2000).x, 3.f, 1e-5f, "no farther than the window");

    CHECK(beliefs.take(word(1, Source::seen, {50.f, 0.f, 0.f}, 0.f, 9000), true, 9000, 0, careful).acquired);
    CHECK(belief.vel.x == 0.f, "a gap says nothing about the speed");
    beliefs.take(word(1, Source::report_radio, {7.f, 0.f, 0.f}, 0.f, 9500), true, 9500, 0, careful);
    CHECK_NEAR(place_at(belief, 60000, 2000).x, 7.f, 0.f, "what was told stands still");
}

TEST(belief, the_oldest_stranger_gives_way_first)
{
    Beliefs beliefs;
    beliefs.take(word(1, Source::heard_step, {}, 1.f, 1000), true, 1000, 0, careful);
    beliefs.take(word(2, Source::heard_step, {}, 1.f, 2000), false, 2000, 0, careful);
    beliefs.take(word(3, Source::heard_step, {}, 1.f, 3000), false, 3000, 0, careful);
    CHECK(beliefs.take(word(4, Source::heard_step, {}, 1.f, 4000), true, 4000, 0, careful).evicted);
    CHECK(beliefs.find(1) && !beliefs.find(2) && beliefs.find(3) && beliefs.find(4));
    beliefs.take(word(5, Source::heard_step, {}, 1.f, 5000), true, 5000, 0, careful);
    CHECK(beliefs.take(word(6, Source::heard_step, {}, 1.f, 6000), true, 6000, 0, careful).evicted);
    CHECK(!beliefs.find(1) && beliefs.size() == 3, "among enemies the oldest");
}

TEST(belief, of_two_words_among_mutants_the_newer_counts)
{
    for (const bool older_first : {true, false})
    {
        Beliefs beliefs;
        const Estimate older = word(1, Source::kin, {1.f, 0.f, 0.f}, 0.f, 39999);
        const Estimate newer = word(1, Source::scent, {2.f, 0.f, 0.f}, 0.f, 40000);
        beliefs.take(older_first ? older : newer, true, 60000, 0, newest);
        beliefs.take(older_first ? newer : older, true, 60000, 0, newest);
        CHECK_NEAR(beliefs.find(1)->e.pos.x, 2.f, 0.f, "older first: %d", int(older_first));
    }

    Beliefs many;
    for (u16 id = 0; id < 200; ++id)
        CHECK(!many.take(word(id, Source::scent, {}, 0.f, 1000), true, 1000, 0, newest).evicted);
    CHECK(many.size() == 200);
}

TEST(belief, a_review_changes_and_forgets)
{
    Beliefs beliefs;
    for (u16 id = 1; id <= 3; ++id)
        beliefs.take(word(id, Source::heard_step, {}, 1.f, 1000), false, 1000, 0, careful);
    beliefs.review([](Belief& belief) {
        belief.enemy = true;
        return belief.e.target != 2;
    });
    CHECK(beliefs.size() == 2 && !beliefs.find(2));
    CHECK(beliefs.find(1)->enemy && beliefs.find(3)->enemy);
    CHECK(beliefs.forget(1) && !beliefs.forget(1));
}
