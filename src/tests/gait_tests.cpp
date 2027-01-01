// Copyright (c) 2026 Grizzly
// Released under the MIT licence, see License.txt
//
// What the feet of a clip tell of it, on made-up legs whose speed, turn and steps are known: walks in place and walks that
// travel, a limp, feet that slide, clips that hold nothing.
#include "xrCore/xrCore.h"

#include "Include/xrRender/animation_blend.h"
#include "xrCore/Animation/Gait.h"
#include "xrCore/Threading/TaskManager.hpp"

#include "check.h"

#include <algorithm>
#include <cmath>
#include <functional>
#include <limits>
#include <memory>
#include <thread>
#include <vector>

namespace
{
constexpr float degree = PI / 180.f;
constexpr float ankle = 0.08f;
constexpr float edge = 2.f / 30.f; // an edge of a contact is found to about a key

using Course = std::function<gait::Way(float)>;

Fvector turned(const Fvector& v, const float angle)
{
    return {v.x * std::cos(angle) + v.z * std::sin(angle), v.y, v.z * std::cos(angle) - v.x * std::sin(angle)};
}

// Goes evenly, for ever in both directions of the time.
Course even(const Fvector& velocity, const float spin)
{
    return [velocity, spin](const float seconds) {
        constexpr int steps = 400;
        gait::Way way;
        way.heading = spin * seconds;
        if (std::fabs(spin) < 1e-6f)
            way.place.mul(velocity, seconds);
        else
        {
            for (int i = 0; i < steps; ++i)
                way.place.mad(turned(velocity, way.heading * (float(i) + 0.5f) / steps), seconds / steps);
        }
        return way;
    };
}

// Along Z: stands until `starts`, is at full speed `ramp` later, falls to a stand in the same time from `stops` on.
Course start_and_stop(const float speed, const float starts, const float ramp, const float stops)
{
    return [=](const float seconds) {
        const auto rise = [&](const float since) {
            const float t = std::max(since, 0.f);
            return t < ramp ? 0.5f * speed * t * t / ramp : speed * (t - 0.5f * ramp);
        };
        gait::Way way;
        way.place.z = rise(seconds - starts) - rise(seconds - stops);
        return way;
    };
}

struct Step
{
    float lifts, lands;
};

struct Foot
{
    Fvector home{}; // under the body, where it stands in the middle of its stand
    std::vector<Step> steps; // in their order
    Course course; // of the ground under it: that of the body as a rule
};

// A body on made-up legs: a foot stands where it came down, in between it swings to its next place.
struct Puppet
{
    Course body;
    std::vector<Foot> feet;
    u32 frames{};
    float leg{0.9f};
    bool stops_at_end{};
    bool travels{};
    Fvector root{}; // where the root is on the body

    u32 bones() const { return 2 + 3 * u32(feet.size()); }

    gait::Legs legs() const
    {
        gait::Legs made;
        made.root = 0;
        made.pelvis = 1;
        made.length = leg;
        for (u32 foot = 0; foot < feet.size(); ++foot)
        {
            gait::Leg one;
            one.thigh = u16(2 + 3 * foot);
            one.calf = u16(3 + 3 * foot);
            one.foot = u16(4 + 3 * foot);
            one.tip = {0.f, -ankle, 0.16f};
            one.heel = {0.f, -ankle, -0.08f};
            one.side = {0.05f, -ankle, 0.04f};
            made.legs.push_back(one);
        }
        return made;
    }

    static Fmatrix place(const gait::Way& way, const Fvector& on_it)
    {
        Fmatrix made;
        made.rotateY(way.heading);
        made.c.add(turned(on_it, way.heading), way.place);
        return made;
    }

    // Where the foot is and how it is turned, in the space of the ground.
    static Fmatrix foot_at(const Foot& foot, const float seconds)
    {
        const auto stands = [&foot](const size_t step) { // after this many steps
            const float from = step ? foot.steps[step - 1].lands : foot.steps.front().lifts;
            const float to = step < foot.steps.size() ? foot.steps[step].lifts : foot.steps.back().lands;
            Fvector home = foot.home;
            home.y = ankle;
            return place(foot.course(step && step < foot.steps.size() ? 0.5f * (from + to) : step ? 1e3f : -1e3f), home);
        };
        if (foot.steps.empty())
        {
            Fvector home = foot.home;
            home.y = ankle;
            return place(foot.course(seconds), home);
        }
        size_t step = 0;
        while (step < foot.steps.size() && foot.steps[step].lands <= seconds)
            ++step;
        const Fmatrix from = stands(step);
        if (step == foot.steps.size() || seconds <= foot.steps[step].lifts)
            return from;
        const Fmatrix to = stands(step + 1);
        const float share = (seconds - foot.steps[step].lifts) / (foot.steps[step].lands - foot.steps[step].lifts);
        const float eased = share * share * (3.f - 2.f * share);
        Fmatrix made;
        const float was = std::atan2(from.k.x, from.k.z);
        made.rotateY(was + std::remainder(std::atan2(to.k.x, to.k.z) - was, PI_MUL_2) * eased);
        made.c.lerp(from.c, to.c, eased);
        made.c.y += 0.12f * std::sin(PI * share);
        return made;
    }

    gait::Pose pose() const
    {
        return [puppet = *this](const float seconds, const std::span<Fmatrix> places) {
            const gait::Way at = puppet.body(seconds);
            const Fmatrix goes = place(puppet.travels ? at : gait::Way{}, {});
            places[0] = place(puppet.travels ? at : gait::Way{}, {puppet.root.x, puppet.leg, puppet.root.z});
            places[1] = places[0];
            for (u32 i = 0; i < puppet.feet.size(); ++i)
            {
                const Foot& foot = puppet.feet[i];
                // From the ground to the space of the body that goes over it.
                const Fmatrix to_body = Fmatrix().invert(place(foot.course(seconds), {}));
                Fmatrix ankle_at = Fmatrix().mul_43(to_body, foot_at(foot, seconds));
                ankle_at.mulA_43(goes);
                Fvector hip{foot.home.x, puppet.leg, foot.home.z};
                goes.transform_tiny(hip);
                places[2 + 3 * i] = goes;
                places[2 + 3 * i].c = hip;
                places[3 + 3 * i] = goes;
                places[3 + 3 * i].c.lerp(hip, ankle_at.c, 0.5f);
                places[4 + 3 * i] = ankle_at;
            }
        };
    }

    gait::Gait measured() const { return gait::measure(legs(), bones(), {frames, stops_at_end}, pose()); }
};

// Steps that repeat for ever: a foot comes down at `at` of every cycle and stands for `stands` of it.
std::vector<Step> cycles(const float cycle, const float at, const float stands, const float seconds)
{
    std::vector<Step> steps;
    for (int turn = -3; (float(turn) + at) * cycle < seconds + 3.f * cycle; ++turn)
        steps.push_back({(float(turn) + at - 1.f + stands) * cycle, (float(turn) + at) * cycle});
    return steps;
}

struct Beat
{
    float at, stands;
};

Puppet walk(const Fvector& velocity, const float spin, const float seconds, const std::vector<Beat>& beats,
    const u32 steps = 1, const float leg = 0.9f)
{
    Puppet made;
    made.body = even(velocity, spin);
    made.frames = u32(std::lround(seconds * 30.f)) + 1;
    made.leg = leg;
    for (u32 foot = 0; foot < beats.size(); ++foot)
    {
        const float aside = foot % 2 ? 0.12f : -0.12f;
        const float along = beats.size() < 3 ? 0.f : foot < 2 ? 0.25f : -0.25f;
        made.feet.push_back(
            {{aside, 0.f, along}, cycles(seconds / float(steps), beats[foot].at, beats[foot].stands, seconds), made.body});
    }
    return made;
}

const std::vector<Beat> on_two{{0.13f, 0.6f}, {0.63f, 0.6f}};

bool is_finite(const gait::Gait& found)
{
    bool finite = std::isfinite(found.seconds) && std::isfinite(found.speed()) &&
        std::isfinite(found.spin);
    for (const float when : {-1.f, 0.f, 0.01f, 0.5f, 1e6f, std::numeric_limits<float>::quiet_NaN()})
    {
        const gait::Way way = found.way_at(when);
        finite = finite && std::isfinite(way.place.magnitude()) && std::isfinite(way.heading) && std::isfinite(way.speed) &&
            std::isfinite(found.velocity_at(when).magnitude()) && std::isfinite(found.phase_at(when)) &&
            std::isfinite(found.moment_of(when));
        for (u32 foot = 0; foot < gait::most_feet; ++foot)
            finite = finite && std::isfinite(found.lands_in(foot, when));
    }
    return finite;
}
} // namespace

TEST(gait, the_speed_of_a_walk_in_any_direction)
{
    for (const Fvector& velocity : {Fvector{0.f, 0.f, 1.5f}, Fvector{0.f, 0.f, -1.3f}, Fvector{1.4f, 0.f, 0.f},
             Fvector{-1.4f, 0.f, 0.f}, Fvector{1.f, 0.f, 1.1f}, Fvector{0.f, 0.f, 2.6f}})
    {
        const gait::Gait found = walk(velocity, 0.f, 1.f, on_two).measured();
        CHECK(found.kind == gait::Kind::Loop && found.loops && !found.travels && found.way.empty(), "%g %g: kind %d",
            velocity.x, velocity.z, int(found.kind));
        CHECK(Fvector().sub(found.velocity, velocity).magnitude() < 0.03f * velocity.magnitude(), "%g %g: %g %g", velocity.x,
            velocity.z, found.velocity.x, found.velocity.z);
        CHECK(std::fabs(found.spin) < 0.03f, "%g", found.spin);
        CHECK_NEAR(found.seconds, 1.f, 1e-5f);
        for (u32 foot = 0; foot < 2; ++foot)
        {
            CHECK(found.feet[foot].strikes.size() == 1 && found.feet[foot].stands.size() == (foot ? 2u : 1u));
            if (found.feet[foot].strikes.size() == 1)
                CHECK_NEAR(found.feet[foot].strikes[0], on_two[foot].at, edge, "foot %u", foot);
        }
        CHECK_NEAR(found.feet[0].stands[0].ends, 0.73f, edge);
        CHECK(found.velocity_at(0.4f).similar(found.velocity));
        CHECK(found.way_at(2.f).place.similar(Fvector().mul(found.velocity, 2.f)));
    }
}

TEST(gait, a_walk_that_turns)
{
    for (const float spin : {0.6f, -0.35f})
    {
        const gait::Gait found = walk({0.f, 0.f, 1.4f}, spin, 1.f, on_two).measured();
        CHECK(found.kind == gait::Kind::Loop);
        CHECK_NEAR(found.spin, spin, 0.05f);
        CHECK_NEAR(found.velocity.z, 1.4f, 0.05f);
        CHECK_NEAR(found.velocity.x, 0.f, 0.05f);
        // It grows as the headings of the engine: the way bends to where the model is turned.
        const gait::Way way = found.way_at(1.f);
        CHECK((way.place.x > 0.f) == (spin > 0.f) && (way.heading > 0.f) == (spin > 0.f));
    }
    const gait::Gait spot = walk({0.f, 0.f, 0.f}, 1.2f, 1.f, on_two).measured();
    CHECK(spot.kind == gait::Kind::Turn && spot.known() && !spot.goes(), "kind %d", int(spot.kind));
    CHECK_NEAR(spot.spin, 1.2f, 0.12f);
    CHECK(spot.speed() < 0.1f, "%g", spot.speed());
}

TEST(gait, a_limp_keeps_its_steps)
{
    // One leg stands for less than half as long as the other: the ground still goes as fast under both.
    const gait::Gait limp = walk({0.f, 0.f, 1.2f}, 0.f, 1.2f, {{0.1f, 0.7f}, {0.75f, 0.35f}}).measured();
    CHECK(limp.kind == gait::Kind::Loop);
    CHECK_NEAR(limp.velocity.z, 1.2f, 0.04f);
    CHECK_NEAR(limp.lands_in(1, limp.moment_of(0.f)), 0.65f * 1.2f, 2.f * edge);

    // A ground that goes twice as fast under one foot as under the other is none.
    Puppet apart = walk({0.f, 0.f, 1.2f}, 0.f, 1.f, on_two);
    apart.feet[1].course = even({0.f, 0.f, 2.4f}, 0.f);
    CHECK(!apart.measured().known());
}

TEST(gait, feet_that_slide_tell_nothing)
{
    // Back and forth over the floor, never at rest: either way would do.
    Puppet slides = walk({0.f, 0.f, 0.f}, 0.f, 1.f, {{0.f, 0.f}, {0.f, 0.f}});
    for (u32 foot = 0; foot < 2; ++foot)
    {
        slides.feet[foot].steps.clear();
        slides.feet[foot].course = [foot](const float seconds) {
            gait::Way way;
            way.place.z = (foot ? -0.35f : 0.35f) * std::sin(PI_MUL_2 * seconds);
            return way;
        };
    }
    // Its feet go with a body of their own, over one that stays.
    const gait::Pose stands = slides.pose();
    const std::vector<Foot> feet = slides.feet;
    const gait::Pose pose = [stands, feet](const float seconds, const std::span<Fmatrix> places) {
        stands(seconds, places);
        for (u32 foot = 0; foot < 2; ++foot)
            places[4 + 3 * foot].c.add(feet[foot].course(seconds).place);
    };
    const gait::Gait found = gait::measure(slides.legs(), slides.bones(), {31, false}, pose);
    CHECK(!found.known(), "kind %d", int(found.kind));
    CHECK(found.phase_at(0.3f) < 0.f && !found.stands(0, 0.3f) && found.lands_in(0, 0.3f) < 0.f);
}

TEST(gait, a_contact_over_the_seam)
{
    const gait::Gait found = walk({0.f, 0.f, 1.5f}, 0.f, 1.f, {{0.75f, 0.52f}, {0.25f, 0.52f}}).measured();
    CHECK(found.known() && found.feet[0].stands.size() == 2 && found.feet[0].strikes.size() == 1);
    if (found.feet[0].stands.size() != 2 || found.feet[0].strikes.empty())
        return;
    CHECK(found.feet[0].stands[0].begins == 0.f && found.feet[0].stands[1].ends == found.seconds);
    CHECK_NEAR(found.feet[0].stands[0].ends, 0.27f, edge);
    CHECK_NEAR(found.feet[0].stands[1].begins, 0.75f, edge);
    CHECK_NEAR(found.feet[0].strikes[0], 0.75f, edge);
    for (const float seconds : {0.f, 0.1f, 0.95f, 1.f, 7.1f, -0.05f})
        CHECK(found.stands(0, seconds), "at %g s", seconds);
    CHECK(!found.stands(0, 0.5f));
    CHECK_NEAR(found.lands_in(0, 0.5f), 0.25f, edge);
    CHECK_NEAR(found.lands_in(0, 0.95f), 0.8f, edge);
}

TEST(gait, two_steps_in_a_clip)
{
    const gait::Gait found = walk({0.f, 0.f, 1.5f}, 0.f, 2.f, on_two, 2).measured();
    CHECK(found.kind == gait::Kind::Loop && found.feet[0].strikes.size() == 2 && found.feet[1].strikes.size() == 2);
    CHECK_NEAR(found.phase_at(0.4f), found.phase_at(1.4f), 0.03f);
    CHECK(found.moment_of(0.5f) < 1.2f);
    for (u32 i = 0; i < 20; ++i)
        CHECK_NEAR(found.phase_at(found.moment_of(float(i) / 20.f)), float(i) / 20.f, 1e-3f);
}

TEST(gait, four_legs_of_a_trot)
{
    const gait::Gait found =
        walk({0.f, 0.f, 2.5f}, 0.f, 0.5f, {{0.1f, 0.5f}, {0.6f, 0.5f}, {0.6f, 0.5f}, {0.1f, 0.5f}}, 1, 0.5f).measured();
    CHECK(found.kind == gait::Kind::Loop && found.feet.size() == 4, "kind %d", int(found.kind));
    CHECK_NEAR(found.velocity.z, 2.5f, 0.1f);
    CHECK(std::fabs(found.velocity.x) < 0.05f && std::fabs(found.spin) < 0.1f);
    for (u32 foot = 0; foot < found.feet.size(); ++foot)
    {
        CHECK(found.feet[foot].strikes.size() == 1, "foot %u: %zu", foot, found.feet[foot].strikes.size());
        CHECK_NEAR(found.lands_in(foot, 0.2f), foot == 1 || foot == 2 ? 0.1f : 0.35f, edge, "foot %u", foot);
    }
}

namespace
{
// Stands for half a second, goes three metres at 1.5 m/s, stands again.
Puppet way_through()
{
    Puppet made;
    made.body = start_and_stop(1.5f, 0.5f, 0.5f, 2.5f);
    made.frames = 106;
    made.stops_at_end = true;
    made.travels = true;
    const auto foot = [&made](const float aside, const std::vector<Step>& steps) {
        made.feet.push_back({{aside, 0.f, 0.f}, steps, made.body});
    };
    foot(-0.12f, {{0.5f, 0.85f}, {1.2f, 1.55f}, {1.9f, 2.25f}, {2.6f, 2.95f}});
    foot(0.12f, {{0.85f, 1.2f}, {1.55f, 1.9f}, {2.25f, 2.6f}, {2.95f, 3.2f}});
    return made;
}

// A piece of it, as a clip of its own that begins where the body is then.
Puppet piece(const Puppet& whole, const float from, const float to)
{
    Puppet made = whole;
    const gait::Way began = whole.body(from);
    made.frames = u32(std::lround((to - from) * 30.f)) + 1;
    made.body = [body = whole.body, from, began](const float seconds) {
        gait::Way way = body(seconds + from);
        way.place.sub(began.place);
        return way;
    };
    for (Foot& foot : made.feet)
    {
        foot.course = made.body;
        for (Step& step : foot.steps)
        {
            step.lifts -= from;
            step.lands -= from;
        }
    }
    return made;
}
} // namespace

TEST(gait, a_clip_that_travels)
{
    const Puppet whole = way_through();
    const gait::Gait found = whole.measured();
    CHECK(found.travels && !found.loops && found.kind == gait::Kind::Other && found.goes(), "kind %d", int(found.kind));
    CHECK(found.way.size() == whole.frames);
    for (float seconds = 0.f; seconds <= 3.5f; seconds += 0.1f)
    {
        const float off = Fvector().sub(found.way_at(seconds).place, whole.body(seconds).place).magnitude();
        CHECK(off < 0.07f, "%g m off at %g s", off, seconds);
    }
    CHECK_NEAR(found.way_at(3.5f).place.z, 3.f, 1e-3f);
    CHECK_NEAR(found.velocity_at(1.75f).z, 1.5f, 0.05f);
    CHECK_NEAR(found.velocity_at(0.05f).z, 0.f, 0.05f);
    CHECK_NEAR(found.velocity.z, 3.f / 3.5f, 0.02f);
    // Who stands at the beginning does not come down there.
    CHECK(found.feet[0].strikes.size() == 4 && found.feet[1].strikes.size() == 4);
    CHECK(found.stands(0, 0.2f) && found.stands(1, 0.2f) && !found.stands(0, 1.4f) && found.stands(1, 3.4f));
    CHECK_NEAR(found.lands_in(1, 0.f), 1.2f, edge);
    CHECK(found.lands_in(1, 3.4f) < 0.f);

    const gait::Gait start = piece(whole, 0.f, 2.f).measured(), stop = piece(whole, 1.5f, 3.5f).measured();
    CHECK(start.kind == gait::Kind::Start && start.travels, "kind %d", int(start.kind));
    CHECK(stop.kind == gait::Kind::Stop && stop.travels, "kind %d", int(stop.kind));
}

TEST(gait, a_start_in_place)
{
    // The same start with the way taken out of the root: only the feet tell that the speed rises.
    Puppet start = piece(way_through(), 0.f, 2.f);
    start.travels = false;
    const gait::Gait found = start.measured();
    CHECK(found.kind == gait::Kind::Start && !found.travels, "kind %d", int(found.kind));
    CHECK(found.way.size() == start.frames);
    CHECK_NEAR(found.velocity_at(1.8f).z, 1.5f, 0.12f);
    CHECK_NEAR(found.velocity_at(0.1f).z, 0.f, 0.1f);
    CHECK_NEAR(found.way_at(2.f).place.z, start.body(2.f).place.z, 0.2f);
}

TEST(gait, a_loop_that_travels)
{
    Puppet goes = walk({0.2f, 0.f, 1.5f}, 0.5f, 1.f, on_two);
    goes.travels = true;
    goes.root = {0.1f, 0.f, 0.2f}; // the root hangs beside the middle: the way is that of the model all the same
    const gait::Gait found = goes.measured();
    CHECK(found.kind == gait::Kind::Loop && found.loops && found.travels, "kind %d", int(found.kind));
    CHECK_NEAR(found.velocity.x, 0.2f, 0.02f);
    CHECK_NEAR(found.velocity.z, 1.5f, 0.02f);
    CHECK_NEAR(found.spin, 0.5f, 0.01f);
    for (const float seconds : {0.3f, 1.f, 2.4f})
    {
        const gait::Way is = found.way_at(seconds), wanted = goes.body(seconds);
        CHECK(is.place.similar(wanted.place, 0.02f), "%g s: %g %g, not %g %g", seconds, is.place.x, is.place.z, wanted.place.x,
            wanted.place.z);
        CHECK_NEAR(is.heading, wanted.heading, 0.01f);
    }
}

TEST(gait, a_turn_the_root_makes)
{
    Puppet turns = walk({0.f, 0.f, 0.f}, 90.f * degree, 1.f, on_two);
    turns.travels = turns.stops_at_end = true;
    const gait::Gait found = turns.measured();
    CHECK(found.kind == gait::Kind::Turn && found.travels && !found.loops, "kind %d", int(found.kind));
    CHECK_NEAR(found.way_at(1.f).heading, 90.f * degree, 0.01f);
    CHECK_NEAR(found.way_at(0.5f).heading, 45.f * degree, 0.02f);
}

TEST(gait, a_lean_is_no_way)
{
    // The pelvis goes 0.3 m forward over feet that stay: an attack, a look over an edge.
    Puppet stands = walk({0.f, 0.f, 0.f}, 0.f, 1.f, on_two);
    stands.stops_at_end = true;
    const gait::Pose still = stands.pose();
    const gait::Pose leans = [still](const float seconds, const std::span<Fmatrix> places) {
        still(0.68f, places);
        places[0].c.z += 0.3f * seconds;
        places[1].c.z += 0.3f * seconds;
    };
    const gait::Gait found = gait::measure(stands.legs(), stands.bones(), {31, true}, leans);
    CHECK(found.kind == gait::Kind::Idle && !found.travels, "kind %d", int(found.kind));
    CHECK(found.speed() == 0.f && found.spin == 0.f);
}

TEST(gait, the_phase_and_its_inverse)
{
    const gait::Gait found = walk({0.f, 0.f, 1.5f}, 0.f, 0.9f, on_two).measured();
    CHECK(found.feet[0].strikes.size() == 1);
    if (found.feet[0].strikes.empty())
        return;
    CHECK_NEAR(found.phase_at(found.feet[0].strikes[0]), 0.f, 1e-5f);
    float before = found.phase_at(0.f);
    for (u32 i = 1; i <= 2700; ++i)
    {
        const float phase = found.phase_at(float(i) / 1000.f);
        CHECK(phase >= 0.f && phase < 1.f);
        float way = phase - before;
        if (way < -0.5f)
            way += 1.f;
        CHECK_NEAR(way, 1.f / 900.f, 1e-4f, "at %u ms", i);
        before = phase;
    }
    for (u32 i = 0; i < 100; ++i)
    {
        const float phase = float(i) / 100.f;
        const float moment = found.moment_of(phase);
        CHECK(moment >= 0.f && moment < found.seconds);
        CHECK_NEAR(found.phase_at(moment), phase, 1e-4f);
    }
    for (float seconds = 0.005f; seconds < 0.9f; seconds += 0.05f)
        CHECK_NEAR(found.moment_of(found.phase_at(seconds)), seconds, 1e-4f);
}

TEST(gait, clips_that_hold_nothing)
{
    const Puppet man = walk({0.f, 0.f, 1.5f}, 0.f, 1.f, on_two);
    const gait::Pose goes = man.pose();
    const gait::Pose still = [goes](const float, const std::span<Fmatrix> places) { goes(0.7f, places); };
    for (const bool stops : {false, true})
    {
        for (u32 frames = 0; frames < 9; ++frames)
        {
            const gait::Gait moves = gait::measure(man.legs(), man.bones(), {frames, stops}, goes);
            CHECK(is_finite(moves), "%u frames", frames);
            CHECK(frames > 3 || !moves.goes(), "%u frames: kind %d", frames, int(moves.kind));
            const gait::Gait stands = gait::measure(man.legs(), man.bones(), {frames, stops}, still);
            CHECK(is_finite(stands), "%u frames", frames);
            CHECK(stands.kind == (frames ? gait::Kind::Idle : gait::Kind::Unknown), "%u frames: kind %d", frames,
                int(stands.kind));
        }
        const gait::Gait stands = gait::measure(man.legs(), man.bones(), {60, stops}, still);
        CHECK(stands.kind == gait::Kind::Idle && stands.speed() == 0.f);
        CHECK(stands.stands(0, 1.f) && stands.phase_at(1.f) < 0.f && stands.lands_in(0, 1.f) < 0.f);
        CHECK(is_finite(stands));
    }

    // A leg the model has not, no legs at all, a pose that is broken, no pose.
    gait::Legs lame = man.legs();
    lame.legs[0] = {};
    const gait::Gait one = gait::measure(lame, man.bones(), {31, false}, goes);
    CHECK(is_finite(one) && one.feet.size() == 2 && one.feet[0].stands.empty());
    lame.legs[1].foot = 200;
    CHECK(!gait::measure(lame, man.bones(), {31, false}, goes).known());
    CHECK(!gait::measure({}, man.bones(), {31, false}, goes).known());
    CHECK(!gait::measure(man.legs(), man.bones(), {31, false}, {}).known());
    const gait::Pose torn = [goes](const float seconds, const std::span<Fmatrix> places) {
        goes(seconds, places);
        places[4].c.x = std::numeric_limits<float>::quiet_NaN();
    };
    const gait::Gait broken = gait::measure(man.legs(), man.bones(), {31, false}, torn);
    CHECK(!broken.known() && is_finite(broken));

    // Who hangs in the air does not stand.
    const gait::Pose lifted = [still](const float seconds, const std::span<Fmatrix> places) {
        still(seconds, places);
        for (Fmatrix& place : places)
            place.c.y += 1.f;
    };
    CHECK(!gait::measure(man.legs(), man.bones(), {31, false}, lifted).known());
}

TEST(gait, a_book_answers_everybody_alike)
{
    constexpr u32 motions = 40;
    const auto puppet = [](const u32 motion) { return walk({0.f, 0.f, 0.8f + 0.03f * float(motion)}, 0.f, 0.8f, on_two); };
    const auto source_of = [&](const u32 motion) {
        const Puppet made = puppet(motion);
        return gait::Book::Source{{made.frames, false}, made.pose()};
    };
    gait::Book book;
    CHECK(!book.legs() && !book.find(1, [&] { return source_of(1); }) && !book.now(1, [&] { return source_of(1); }).known());
    book.legs({}, 8);
    CHECK(!book.legs());
    book.legs(puppet(0).legs(), puppet(0).bones());
    const gait::Legs* const told = book.legs();
    CHECK(told && told->legs.size() == 2);
    book.legs(puppet(0).legs(), 3);
    CHECK(book.legs() == told);

    constexpr u32 askers = 6;
    std::vector<std::vector<const gait::Gait*>> answers(askers, std::vector<const gait::Gait*>(motions));
    {
        std::vector<std::jthread> threads;
        for (u32 asker = 0; asker < askers; ++asker)
        {
            threads.emplace_back([&, asker] {
                const tests::Stopwatch watch;
                for (u32 i = 0; i < motions; ++i)
                {
                    const u32 motion = asker % 2 ? motions - 1 - i : i;
                    const auto source = [&] { return source_of(motion); };
                    if (asker == 0)
                    {
                        answers[asker][motion] = &book.now(motion, source);
                        continue;
                    }
                    const gait::Gait*& answer = answers[asker][motion];
                    do
                    {
                        std::this_thread::yield();
                        answer = book.find(motion, source);
                    } while (!answer && watch.ms() < 30000.);
                }
            });
        }
    }
    for (u32 motion = 0; motion < motions; ++motion)
    {
        const gait::Gait* const answer = answers[0][motion];
        CHECK(answer && answer->known(), "motion %u", motion);
        if (!answer)
            continue;
        CHECK_NEAR(answer->velocity.z, 0.8f + 0.03f * float(motion), 0.06f, "motion %u", motion);
        for (u32 asker = 1; asker < askers; ++asker)
            CHECK(answers[asker][motion] == answer, "motion %u, asker %u", motion, asker);
        CHECK(book.find(motion, [&] { return source_of(motion); }) == answer);
    }
}

TEST(gait, a_book_that_goes_leaves_no_job_behind)
{
    const Puppet man = walk({0.f, 0.f, 1.5f}, 0.f, 1.f, on_two);
    const auto held = std::make_shared<int>(0);
    {
        gait::Book book;
        book.legs(man.legs(), man.bones());
        for (u32 motion = 0; motion < 100; ++motion)
        {
            // Numbers of motions as the engine has them: the set above, the motion below.
            const gait::Pose pose = [goes = man.pose(), held](const float seconds, const std::span<Fmatrix> places) {
                goes(seconds, places);
            };
            book.find((motion % 3) << 16 | motion, [&] { return gait::Book::Source{{man.frames, false}, pose}; });
        }
    }
    CHECK(held.use_count() == 1, "%ld", held.use_count());
}

TEST(gait, the_rate_follows_the_body)
{
    const gait::Gait found = walk({0.f, 0.f, 1.5f}, 0.f, 1.f, on_two).measured();
    const auto after = [&](CBlend& blend, const float body, const float seconds, const u32 frames) {
        for (u32 frame = 0; frame < frames; ++frame)
            gait::keep_pace(blend, found, 1.2f, body, seconds / float(frames));
        return blend.speed;
    };
    const auto plays = [] {
        CBlend blend;
        blend.playing = true;
        blend.speed = 1.2f;
        blend.timeTotal = 31.f / 30.f;
        return blend;
    };
    // The clip goes 1.8 m/s at the rate of its file. A part of the difference is left to the stride.
    CBlend blend = plays();
    CHECK_NEAR(after(blend, 2.f, 0.5f, 30), 1.2f * std::sqrt(2.f / 1.8f), 0.03f);
    CHECK_NEAR(after(blend, 9.f, 0.5f, 30), 1.2f * gait::g_pace->most_rate, 0.001f);
    CHECK_NEAR(after(blend, 0.3f, 0.5f, 30), 1.2f * gait::g_pace->least_rate, 0.001f);
    const float kept = blend.speed;
    CHECK(after(blend, 0.f, 0.5f, 30) == kept, "who stands keeps his rate");
    CBlend slow = plays(), fast = plays();
    CHECK_NEAR(after(slow, 9.f, 0.2f, 3), after(fast, 9.f, 0.2f, 29), 1e-3f);
    CHECK(slow.speed > 1.2f * 1.19f);

    // What stops at its end, does not play, or tells nothing of its feet is left alone.
    CBlend ends = plays();
    ends.stop_at_end = true;
    CBlend rests = plays();
    rests.playing = false;
    CHECK(after(ends, 9.f, 0.5f, 5) == 1.2f && after(rests, 9.f, 0.5f, 5) == 1.2f);
    CBlend unknown = plays();
    gait::keep_pace(unknown, gait::Gait{}, 1.2f, 9.f, 0.5f);
    CHECK(unknown.speed == 1.2f);

    const gait::Pace same = gait::pace(1.8f, 1.8f), much = gait::pace(5.f, 1.8f), stands = gait::pace(0.f, 1.8f);
    CHECK_NEAR(same.rate * same.stride, 1.f, 1e-5f);
    CHECK(much.rate == gait::g_pace->most_rate && much.stride == gait::g_pace->most_stride);
    CHECK(stands.rate == 1.f && stands.stride == 1.f);
}
