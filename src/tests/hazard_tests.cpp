// Copyright (c) 2026 Grizzly
// Released under the MIT licence, see License.txt
//
// The detectors' clicks and what an indicator shows, against release 1.6.8.
#include "xrCore/xrCore.h"

#include "xrGame/base/hazard_math.h"

#include "check.h"

namespace
{
float released_period(float shortest, float longest, float distance, float radius, float reach, float power)
{
    float away = distance / 5.f - 0.1f;
    if (distance < radius + 0.9f * reach)
    {
        away *= 0.6f;
        if (distance < radius)
        {
            away *= 0.3f;
            away *= 2.5f - 2.f * power;
        }
    }
    away = away < 0.f ? 0.f : away > 1.f ? 1.f : away;
    return shortest + (longest - shortest) * (away * away);
}
}

TEST(hazard, clicks_come_as_often_as_released)
{
    for (float radius : { 0.5f, 2.f, 7.5f })
        for (float reach : { 3.f, 4.f, 5.f })
            for (float power : { 0.f, 0.3f, 1.1f })
                for (float distance = 0.f; distance < 20.f; distance += 0.25f)
                    CHECK_NEAR(hazard::click_period(0.05f, 2.f, distance, radius, reach, power),
                        released_period(0.05f, 2.f, distance, radius, reach, power), 1e-5f,
                        "distance %.2f radius %.2f reach %.2f power %.2f", distance, radius, reach, power);
}

TEST(hazard, a_reading_fades_the_same_at_any_frame_rate)
{
    for (float seconds : { 0.1f, 0.4f })
    {
        const float whole = hazard::fade(seconds);
        for (int rate : { 30, 60, 144, 500 })
        {
            const int frames = int(seconds * rate + 0.5f);
            float left = 1.f;
            for (int frame = 0; frame < frames; ++frame)
                left *= hazard::fade(seconds / frames);
            CHECK_NEAR(left, whole, 1e-4f, "%d frames a second", rate);
        }
    }
    CHECK_NEAR(hazard::fade(1.f / 60.f), 0.9f * (1.f - 1.f / 60.f), 1e-4f);
    CHECK(hazard::fade(0.f) == 1.f);
}

TEST(hazard, the_level_follows_what_the_protection_leaves)
{
    using hazard::Level;
    CHECK(hazard::judge(0.f, 0.f, 0.05f) == Level::None);
    CHECK(hazard::judge(0.3f, 0.3f, 0.05f) == Level::Covered);
    CHECK(hazard::judge(0.34f, 0.3f, 0.05f) == Level::Close);
    CHECK(hazard::judge(0.36f, 0.3f, 0.05f) == Level::Danger);
}
