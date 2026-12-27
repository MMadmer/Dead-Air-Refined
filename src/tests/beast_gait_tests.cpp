// Copyright (c) 2026 Grizzly
// Released under the MIT licence, see License.txt
//
// How a beast goes: the gait a speed is for, what a turn costs, how the body leans.
#include "xrCore/xrCore.h"

#include "creature/ai/monsters/beast_gait.h"
#include "xrCore/Animation/PoseLayers.h"

#include "check.h"

#include <cmath>

TEST(beast_gait, a_speed_has_its_gait)
{
    // A dog: it walks at 1.2 metres a second and runs at 5.4.
    const beast::Speeds walk = beast::speeds_of(1.2f), run = beast::speeds_of(5.4f);
    CHECK(walk.least < 1.2f && walk.most > 1.2f && run.least < 5.4f && run.most > 5.4f);
    CHECK(!beast::goes_fast(walk, run, 0.f, true));
    CHECK(!beast::goes_fast(walk, run, 1.2f, true));
    CHECK(beast::goes_fast(walk, run, 5.4f, true));
    CHECK(beast::goes_fast(walk, run, 5.4f, false));
    CHECK(beast::goes_fast(walk, run, 20.f, true));

    // Where both are fit the one that is asked for goes.
    const beast::Speeds slow{1.f, 4.f}, fast{2.f, 8.f};
    CHECK(beast::goes_fast(slow, fast, 3.f, true) && !beast::goes_fast(slow, fast, 3.f, false));
}

TEST(beast_gait, the_gait_does_not_flicker)
{
    const beast::Speeds slow{0.5f, 2.f}, fast{3.f, 9.f};
    // About the border between two that leave a gap, and at the edge of one that is asked for.
    const float border = std::sqrt(2.f * 3.f);
    for (const float speed : {border * 0.95f, border * 1.05f})
    {
        CHECK(beast::goes_fast(slow, fast, speed, true, true), "%f", speed);
        CHECK(!beast::goes_fast(slow, fast, speed, true, false), "%f", speed);
    }
    const beast::Speeds near_fast{1.9f, 9.f};
    CHECK(beast::goes_fast(slow, near_fast, 1.8f, true, true));
    CHECK(!beast::goes_fast(slow, near_fast, 1.8f, true, false));
}

TEST(beast_gait, a_turn_costs_speed_and_never_all_of_it)
{
    CHECK_NEAR(beast::kept_in_turn(0.f), 1.f, 0.f);
    CHECK_NEAR(beast::kept_in_turn(PI / 6.f), 1.f, 1e-6f);
    CHECK_NEAR(beast::kept_in_turn(PI / 2.f), 0.4f, 1e-5f);
    CHECK_NEAR(beast::kept_in_turn(PI), 0.2f, 1e-5f);
    float before = 1.f;
    for (u32 degree = 0; degree <= 180; ++degree)
    {
        const float angle = float(degree) * PI / 180.f, kept = beast::kept_in_turn(angle);
        CHECK(kept <= before + 1e-6f && kept >= 0.19f, "%u", degree);
        CHECK_NEAR(kept, beast::kept_in_turn(-angle), 0.f, "%u", degree);
        before = kept;
    }
}

TEST(beast_gait, the_slower_the_tighter)
{
    CHECK_NEAR(beast::tighter(7.f, 7.f), 1.f, 0.f);
    CHECK_NEAR(beast::tighter(9.f, 7.f), 1.f, 0.f);
    CHECK_NEAR(beast::tighter(0.f, 7.f), 1.6f, 1e-5f);
    CHECK_NEAR(beast::tighter(3.f, 0.f), 1.f, 0.f);
    CHECK(beast::tighter(2.f, 7.f) > beast::tighter(5.f, 7.f));
}

TEST(beast_gait, it_leans_into_the_turn)
{
    CHECK_NEAR(beast::lean(7.f, 0.f), 0.f, 0.f);
    CHECK_NEAR(beast::lean(0.f, 3.f), 0.f, 0.f);
    CHECK(beast::lean(5.f, 1.f) > 0.f && beast::lean(5.f, -1.f) < 0.f);
    CHECK(beast::lean(5.f, 2.f) > beast::lean(5.f, 1.f));
    CHECK_NEAR(beast::lean(12.f, 6.f), PI / 15.f, 1e-5f);
    CHECK_NEAR(beast::lean(12.f, -6.f), -PI / 15.f, 1e-5f);
}

// A lean is a turn of the root about the ground under it.
TEST(beast_gait, a_lean_stands_on_the_ground)
{
    constexpr float height = 0.6f, lean = 0.2f;
    poses::LayerStack stack;
    CHECK(stack.add({.bone = 0, .kind = poses::LayerKind::ModelTurn, .value = Fmatrix().rotateZ(-lean)}, 1));
    CHECK(stack.add({.bone = 0,
                        .kind = poses::LayerKind::ModelShift,
                        .value = Fmatrix().translate(height * std::sin(lean), height * (std::cos(lean) - 1.f), 0.f)},
        1));
    Fmatrix root = Fmatrix().translate(0.f, height, 0.f);
    poses::apply(stack.of(0), 0, Fidentity, root);

    Fvector ground, top;
    root.transform_tiny(ground, Fvector().set(0.f, -height, 0.f));
    root.transform_tiny(top, Fvector().set(0.f, 1.f, 0.f));
    CHECK(ground.magnitude() < 1e-5f, "%f %f", ground.x, ground.y);
    CHECK(top.x > 0.1f, "it leans to the right: %f", top.x);
}
