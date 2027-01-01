// Copyright (c) 2026 Grizzly
// Released under the MIT licence, see License.txt
//
// The pace of the game (interface/UITimeDilator.h): it is made of what everybody asks for, so whoever lets go leaves the
// wishes of the others as they are.
#include "xrEngine/stdafx.h"

#include "xrEngine/Accessibility.h"

#include "interface/UITimeDilator.h"

#include "check.h"

namespace
{
constexpr float near_enough = 1e-5f;
}

TEST(time_dilator, a_share_is_of_the_pace_not_of_what_was_seen)
{
    g_accessibility.game_speed = 1.f;
    UITimeDilator dilator;
    dilator.Keep();
    dilator.HoldBack(UITimeDilator::Wheel, 0.25f);
    dilator.HoldBack(UITimeDilator::Photo, 0.5f);
    CHECK_NEAR(Device.time_factor(), 0.125f, near_enough);
    dilator.HoldBack(UITimeDilator::Wheel, 1.f);
    CHECK_NEAR(Device.time_factor(), 0.5f, near_enough);
    dilator.HoldBack(UITimeDilator::Photo, 1.f);
    CHECK_NEAR(Device.time_factor(), 1.f, near_enough);
}

TEST(time_dilator, a_pace_asked_for_outlives_a_window)
{
    g_accessibility.game_speed = 0.7f;
    UITimeDilator dilator;
    dilator.SetUiTimeFactor(0.3f);
    dilator.SetModeEnability(UITimeDilator::Inventory, true);
    dilator.Keep();
    CHECK_NEAR(dilator.Pace(), 0.7f, near_enough);
    CHECK_NEAR(dilator.Asked(), 1.f, near_enough);

    dilator.Ask(2.f);
    dilator.SetCurrentMode(UITimeDilator::Inventory);
    CHECK_NEAR(dilator.Pace(), 0.3f, near_enough);
    dilator.SetCurrentMode(UITimeDilator::None);
    CHECK_NEAR(dilator.Pace(), 2.f, near_enough);

    // The last word counts while the window is open.
    dilator.SetCurrentMode(UITimeDilator::Inventory);
    dilator.Ask(3.f);
    CHECK_NEAR(dilator.Pace(), 3.f, near_enough);

    // The player's own pace is none of somebody else's: it follows his choice.
    dilator.SetCurrentMode(UITimeDilator::None);
    dilator.Ask(0.7f);
    g_accessibility.game_speed = 0.9f;
    dilator.Keep();
    CHECK_NEAR(dilator.Pace(), 0.9f, near_enough);
    dilator.Rest();
    CHECK_NEAR(dilator.Pace(), 1.f, near_enough);
    g_accessibility.game_speed = 1.f;
}

TEST(time_dilator, a_scene_leaves_the_choice_of_the_player)
{
    UITimeDilator dilator;
    dilator.SetUiTimeFactor(0.3f);
    dilator.SetModeEnability(UITimeDilator::Pda, true);
    dilator.LetScene(true);
    dilator.SetCurrentMode(UITimeDilator::Pda);
    CHECK_NEAR(dilator.Pace(), 1.f, near_enough);
    CHECK(dilator.GetModeEnability(UITimeDilator::Pda));
    dilator.LetScene(false);
    CHECK_NEAR(dilator.Pace(), 0.3f, near_enough);
    dilator.Rest();
}
