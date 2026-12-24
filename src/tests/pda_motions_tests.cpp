// Copyright (c) 2026 Grizzly
// Released under the MIT licence, see License.txt

// Which cycle the hands hold the PDA by (xrGame/player/PdaMotions.h): the one that says most of what the player does among
// those a set of motions has, down to the plain idle.

#include "xrCore/xrCore.h"

#include "xrGame/player/PdaMotions.h"

#include "check.h"

#include <algorithm>
#include <initializer_list>
#include <string>
#include <string_view>

namespace
{
std::string idle_among(std::initializer_list<std::string_view> motions, const pda::Pose& pose)
{
    string64 name;
    return pda::idle_of(pose, name, [&](pcstr motion) { return std::ranges::find(motions, motion) != motions.end(); });
}
} // namespace

TEST(pda_motions, a_full_set_says_everything)
{
    const auto has_all = [](pcstr) { return true; };
    string64 name;
    const auto idle = [&](const pda::Pose& pose) { return std::string(pda::idle_of(pose, name, has_all)); };
    CHECK(idle({}) == "anm_idle", "%s", name);
    CHECK(idle({.moves = true}) == "anm_idle_moving", "%s", name);
    CHECK(idle({.crouches = true}) == "anm_idle_crouch", "%s", name);
    CHECK(idle({.moves = true, .crouches = true}) == "anm_idle_moving_crouch", "%s", name);
    CHECK(idle({.sprints = true, .moves = true}) == "anm_idle_sprint", "%s", name);
    CHECK(idle({.raised = true}) == "anm_idle_aim", "%s", name);
    CHECK(idle({.raised = true, .moves = true, .stick = "_up_left"}) == "anm_idle_aim_up_left_moving", "%s", name);
    CHECK(idle({.raised = true, .sprints = true, .moves = true}) == "anm_idle_aim_moving", "%s", name);
}

TEST(pda_motions, a_poor_set_says_what_it_can)
{
    const pda::Pose busy{.raised = true, .moves = true, .crouches = true, .stick = "_left"};
    CHECK(idle_among({"anm_idle_aim_left", "anm_idle_aim_moving_crouch", "anm_idle_aim", "anm_idle"}, busy) == "anm_idle_aim_left");
    CHECK(idle_among({"anm_idle_aim_moving_crouch", "anm_idle_aim", "anm_idle"}, busy) == "anm_idle_aim_moving_crouch");
    CHECK(idle_among({"anm_idle_aim", "anm_idle"}, busy) == "anm_idle_aim");
    CHECK(idle_among({"anm_idle_moving_crouch", "anm_idle"}, busy) == "anm_idle_moving_crouch");
    CHECK(idle_among({"anm_idle"}, busy) == "anm_idle");
    CHECK(idle_among({"anm_idle"}, {.sprints = true, .moves = true}) == "anm_idle");
    CHECK(idle_among({"anm_idle_moving", "anm_idle"}, {.sprints = true, .moves = true}) == "anm_idle_moving");
}

TEST(pda_motions, hands_with_no_motion_are_asked_for_the_plain_one)
{
    CHECK(idle_among({}, {.raised = true, .moves = true, .stick = "_click"}) == "anm_idle");
}
