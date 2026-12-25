// Copyright (c) 2026 Grizzly
// Released under the MIT licence, see License.txt

// What a load of shot sounds like (xrGame/base/combat/Volley.h): one sound where the pellets land together on one stuff, with the
// power of all of them.

#include "xrCore/xrCore.h"

#include "check.h"

#include "xrGame/base/combat/Volley.h"

#include <vector>

namespace
{
constexpr u16 level = u16(-1);

combat::VolleyImpact impact_of(const u32 volley, const float x, const float y, const u32 matter = 1, const u16 object = level)
{
    return {{x, y, 0.f}, volley, matter, object};
}
} // namespace

TEST(combat_volley, a_single_bullet_is_shown_as_it_is)
{
    combat::VolleyShow show;
    const combat::VolleyImpact impacts[] = {impact_of(1, 0.f, 0.f), impact_of(2, 0.f, 0.f), impact_of(3, .1f, 0.f)};
    const auto shows = show.arrange(impacts);
    CHECK(shows.size() == 3);
    for (const combat::ImpactShow& one : shows)
        CHECK(one.loudness == 1.f && one.dust);
}

TEST(combat_volley, a_load_of_shot_sounds_once)
{
    combat::VolleyShow show;
    std::vector<combat::VolleyImpact> impacts;
    for (int i = 0; i < 8; ++i)
        impacts.push_back(impact_of(7, .03f * float(i), .02f * float(i % 3)));
    const auto shows = show.arrange(impacts);
    CHECK_NEAR(shows[0].loudness, 2.f, 1e-6f, "6 dB at most");
    int sounds = 0, dust = 0;
    for (const combat::ImpactShow& one : shows)
    {
        sounds += one.loudness > 0.f;
        dust += one.dust;
    }
    CHECK(sounds == 1 && dust == 3, "%d sounds, %d effects", sounds, dust);
}

TEST(combat_volley, what_is_apart_or_of_other_stuff_is_heard_apart)
{
    combat::VolleyShow show;
    const combat::VolleyImpact impacts[] = {
        impact_of(4, 0.f, 0.f), impact_of(4, .2f, 0.f), // one place
        impact_of(4, 3.f, 0.f), // another
        impact_of(4, 0.f, .1f, 2), // other stuff
        impact_of(4, 0.f, .1f, 1, 15), // a thing
        impact_of(4, .1f, .1f), // the first place again
    };
    const auto shows = show.arrange(impacts);
    CHECK_NEAR(shows[0].loudness, _sqrt(3.f), 1e-6f);
    CHECK(shows[1].loudness == 0.f && shows[1].dust);
    CHECK(shows[2].loudness == 1.f);
    CHECK(shows[3].loudness == 1.f);
    CHECK(shows[4].loudness == 1.f);
    CHECK(shows[5].loudness == 0.f && shows[5].dust);
}

TEST(combat_volley, loudness_is_the_power_of_the_sum)
{
    CHECK(combat::loudness_of(1) == 1.f);
    CHECK_NEAR(20. * std::log10(double(combat::loudness_of(2))), 10. * std::log10(2.), 1e-5);
    CHECK_NEAR(20. * std::log10(double(combat::loudness_of(50))), 6.02, .01);
}
