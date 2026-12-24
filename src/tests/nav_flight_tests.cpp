// Copyright (c) 2026 Grizzly
// Released under the MIT licence, see License.txt
//
// The body in the air (xrNav/FlightBody.h) and the figures it flies (xrNav/FlightFigures.h). What the helicopter of release
// 1.6.8 did in a step is written here as it had it, and the body is held to it.
#include "xrCore/xrCore.h"

#include "check.h"

#include "xrNav/FlightFigures.h"

#include <algorithm>
#include <cmath>

namespace
{
using Nav::FlightBody, Nav::FlightModel, Nav::FlightOrder, Nav::FlightState, Nav::Stoop;

FlightModel helicopter_model()
{
    FlightModel model;
    model.fastest = 30.f;
    model.thrust = 7.f;
    model.brake = 4.f;
    model.turn = {.still = .8f, .by_speed = -.01f};
    model.climb = {.still = .3f, .by_speed = .005f};
    model.slow_down_at = 1.f;
    model.rotor = true;
    model.dip_by_speed = .01f;
    model.dip_rate = .15f;
    model.bank_by_aim = .02f;
    model.bank_rate = .25f;
    return model;
}

FlightModel bird_model()
{
    FlightModel model;
    model.fastest = 8.f;
    model.slowest = 4.f;
    model.dive_speed = 18.f;
    model.thrust = 8.f;
    model.brake = 8.f;
    model.weight = FlightModel::gravity;
    model.turn = {.still = 1.6f};
    model.turn_time = .15f;
    model.climb = {.still = 1.4f};
    model.steepest = 1.2f;
    return model;
}

// The helicopter's step of release 1.6.8.
struct HelicopterOf168
{
    FlightModel m = helicopter_model();
    Fvector place{};
    float heading{}, pitch{}, speed{}, acceleration{};
    Fvector hpb{};

    static float root(const float v0, const float v1, const float a0, const float a1, const float d, const float sign)
    {
        return (v1 + std::sqrt(v1 * v1 - (a1 / (a1 - a0)) * (v1 * v1 - v0 * v0 - 2 * a0 * d)) * sign) / a1;
    }

    static float acceleration_for(const float v0, const float v1, const float d, const float a0, const float a1)
    {
        const float t10 = root(v0, v1, a0, a1, d, 1.f), t11 = root(v0, v1, a0, a1, d, -1.f);
        const float t1 = t10 < 0 ? t11 : t11 < 0 ? t10 : std::min(t10, t11);
        return (v1 - v0 - a1 * t1) / a0 < .001f ? a1 : a0;
    }

    void step(const Fvector* const goal, const float end_speed, const Fvector* const look)
    {
        constexpr float time = .02f;
        float desired = heading, desired_pitch = 0.f;
        Fvector dir{}, wanted{};
        if (goal)
        {
            dir.sub(*goal, place).normalize_safe();
            wanted = dir;
            dir.getHP(desired, desired_pitch);
            if (speed > m.fastest || angle_difference(heading, desired) > m.slow_down_at)
                acceleration = -m.brake;
            else
                acceleration = acceleration_for(
                    speed, std::min(end_speed, m.fastest), place.distance_to(*goal) * .95f, m.thrust, -m.brake);
            const float now = speed;
            angle_lerp(heading, desired, m.turn.at(now), time);
            angle_lerp(pitch, desired_pitch, m.climb.at(now), time);
        }
        else
            acceleration = fis_zero(speed) ? 0.f : -m.brake;
        dir.setHP(heading, pitch);
        place.mad(dir, speed * time + acceleration * time * time / 2.f);
        speed = std::clamp(speed + acceleration * time, 0.f, 1000.f);

        float nose = heading, unused;
        if (look)
            Fvector().sub(*look, place).normalize_safe().getHP(nose, unused);
        angle_lerp(hpb.x, nose, m.turn.at(speed), time);
        angle_lerp(hpb.y, (acceleration < 0 ? 1.f : -1.f) * m.dip_by_speed * speed, m.dip_rate, time);
        const float sign = Fvector().crossproduct(wanted, dir).y > 0.f ? 1.f : -1.f;
        angle_lerp(hpb.z, -angle_difference(heading, desired) * sign * m.bank_by_aim * speed, m.bank_rate, time);
    }
};

// Flies by the orders for so many seconds.
template <class Pilot>
void fly(FlightBody& body, const float seconds, Pilot&& pilot)
{
    for (float time = 0.f; time < seconds; time += FlightBody::step_time)
        body.step(pilot(body.now()));
}

FlightOrder straight_to(const FlightState& self, const Fvector& goal, const float end_speed)
{
    return {.aim = goal, .left = self.position.distance_to(goal), .end_speed = end_speed};
}
} // namespace

TEST(nav_flight, a_helicopter_flies_as_it_did)
{
    const Fvector goals[]{{120.f, 40.f, 60.f}, {-80.f, 25.f, 150.f}, {-90.f, 60.f, -40.f}, {10.f, 30.f, 0.f}};
    const Fvector watched{20.f, 0.f, 20.f};
    HelicopterOf168 before;
    before.place = {0.f, 30.f, 0.f};
    FlightBody body;
    body.model = helicopter_model();
    body.place(before.place, 0.f, 0.f, 0.f);

    float apart = 0.f, turned = 0.f;
    u32 leg = 0;
    for (u32 i = 0; i < 6000; ++i)
    {
        const bool rests = i % 1500 > 1300;
        const float end_speed = leg % 2 ? 0.f : 12.f;
        const Fvector* const look = i % 900 > 600 ? &watched : nullptr;
        const Fvector& goal = goals[leg % std::size(goals)];

        FlightOrder order;
        if (!rests)
            order = straight_to(body.now(), goal, end_speed);
        if (look)
            order.look = *look;
        body.step(order);
        before.step(rests ? nullptr : &goal, end_speed, look);

        apart = std::max(apart, body.now().position.distance_to(before.place));
        for (const auto axis : {&Fvector::x, &Fvector::y, &Fvector::z})
            turned = std::max(turned, angle_difference(body.now().hpb.*axis, before.hpb.*axis));
        if (before.place.distance_to(goal) < 5.f)
            ++leg;
    }
    CHECK(leg > 3, "%u", leg);
    CHECK(apart < .01f, "%f m", apart);
    CHECK(turned < deg2rad(.5f), "%f", rad2deg(turned));
}

TEST(nav_flight, the_frame_rate_changes_nothing)
{
    const auto end_of = [](const float frame) {
        FlightBody body;
        body.model = bird_model();
        body.place({0.f, 10.f, 0.f}, 0.f, 0.f, 6.f);
        for (u32 i = 0; i < u32(std::lround(8.f / frame)); ++i)
            body.go(frame, [](const FlightState& self) { return straight_to(self, {30.f, 20.f, -40.f}, 8.f); });
        return body.seen().position;
    };
    const Fvector slow = end_of(1.f / 15.f), fast = end_of(1.f / 240.f);
    CHECK(slow.distance_to(fast) < .3f, "%f m", slow.distance_to(fast));
}

TEST(nav_flight, a_frame_shows_it_between_two_steps)
{
    FlightBody body;
    body.model = bird_model();
    body.place({0.f, 10.f, 0.f}, 0.f, 0.f, 6.f);
    CHECK(!body.goes());
    Fvector last = body.seen().position;
    float least = flt_max, most = 0.f;
    for (u32 i = 0; i < 300; ++i)
    {
        body.go(.007f, [](const FlightState& self) { return straight_to(self, {0.f, 10.f, 500.f}, 8.f); });
        if (!body.goes())
            continue;
        const Fvector now = body.seen().position;
        if (i > 150)
        {
            least = std::min(least, now.distance_to(last));
            most = std::max(most, now.distance_to(last));
        }
        last = now;
    }
    CHECK(least > .8f * most, "%f .. %f m a frame", least, most);
}

TEST(nav_flight, what_cannot_hang_never_stops)
{
    FlightBody body;
    body.model = bird_model();
    body.place({0.f, 10.f, 0.f}, 0.f, 0.f, 8.f);
    float slowest = flt_max;
    fly(body, 10.f, [&](const FlightState& self) {
        slowest = std::min(slowest, self.speed);
        return FlightOrder{};
    });
    CHECK_NEAR(slowest, body.model.slowest, .01f);
    CHECK_NEAR(body.now().speed, body.model.slowest, .01f);

    body.model = helicopter_model();
    body.place({0.f, 10.f, 0.f}, 0.f, 0.f, 20.f);
    fly(body, 10.f, [](const FlightState&) { return FlightOrder{}; });
    CHECK(body.now().speed == 0.f && body.now().acceleration == 0.f);
}

TEST(nav_flight, a_turn_keeps_its_limits)
{
    FlightBody body;
    body.model = bird_model();
    const auto widest_turn = [&] {
        float widest = 0.f;
        body.place({0.f, 10.f, 0.f}, 0.f, 0.f, 8.f);
        fly(body, 12.f, [&](const FlightState& self) {
            widest = std::max(widest, _abs(self.turning) * self.speed);
            return straight_to(self, {0.f, 10.f, -1000.f}, 8.f);
        });
        CHECK(angle_difference(body.now().heading, PI) < deg2rad(4.f), "%f", rad2deg(body.now().heading));
        return widest;
    };
    const float free = widest_turn();
    body.model.lift = 5.f;
    const float lifted = widest_turn();
    body.model.lift = 0.f;
    body.model.steepest_bank = deg2rad(20.f);
    const float banked = widest_turn();
    CHECK(free > 8.f, "%f", free);
    CHECK(lifted <= 5.2f, "%f", lifted);
    CHECK(banked <= 1.04f * FlightModel::gravity * std::tan(deg2rad(20.f)), "%f", banked);
}

TEST(nav_flight, effort_tells_a_climb_from_a_glide)
{
    FlightBody body;
    body.model = bird_model();
    const auto effort_to = [&](const float height) {
        body.place({0.f, 50.f, 0.f}, 0.f, 0.f, 8.f);
        fly(body, 4.f, [&](const FlightState& self) { return straight_to(self, {0.f, 50.f + height, 100.f}, 8.f); });
        return body.effort();
    };
    CHECK(effort_to(60.f) > .4f, "%f", effort_to(60.f));
    CHECK(effort_to(-60.f) < .05f, "%f", effort_to(-60.f));
    CHECK(effort_to(0.f) < .15f, "%f", effort_to(0.f));

    body.model.upkeep = .3f;
    CHECK_NEAR(effort_to(0.f), .3f, .15f, "%f", effort_to(0.f));
    CHECK(effort_to(-60.f) < .05f, "%f", effort_to(-60.f));
}

TEST(nav_flight, a_bird_circles_a_place)
{
    const Fvector centre{20.f, 30.f, -10.f};
    constexpr float radius = 25.f;
    for (const bool clockwise : {false, true})
    {
        FlightBody body;
        body.model = bird_model();
        body.place({0.f, 10.f, 0.f}, 0.f, 0.f, 8.f);
        const auto pilot = [&](const FlightState& self) {
            return straight_to(self,
                Nav::place_round(centre, radius, clockwise, self.position, body.model.turn_radius(self.speed)), 8.f);
        };
        fly(body, 30.f, pilot);
        float nearest = flt_max, farthest = 0.f, round = 0.f;
        float at = Fvector().sub(body.now().position, centre).getH();
        fly(body, 25.f, [&](const FlightState& self) {
            const Fvector out = Fvector().sub(self.position, centre);
            nearest = std::min(nearest, std::hypot(out.x, out.z));
            farthest = std::max(farthest, std::hypot(out.x, out.z));
            round += angle_difference_signed(out.getH(), at);
            at = out.getH();
            return pilot(self);
        });
        CHECK(nearest > .85f * radius && farthest < 1.1f * radius, "%f .. %f m", nearest, farthest);
        CHECK(clockwise ? round < -PI_MUL_2 : round > PI_MUL_2, "%f", round);
        CHECK_NEAR(body.now().position.y, centre.y, 1.f);
    }
}

TEST(nav_flight, it_sits_down_and_rises)
{
    const Fvector sits{3.f, 8.f, 2.f}, air{9.f, 10.f, 5.f};
    constexpr float pace = 3.f;
    const auto speed_at = [](const Nav::Touch& touch, const float time) {
        Nav::Touch at = touch;
        at.go(time);
        const Fvector here = at.place();
        at.go(.001f);
        return at.place().distance_to(here) / .001f;
    };
    const Nav::Touch down(air, sits, pace, true), up(sits, air, pace, false);
    CHECK(down.place().similar(air) && up.place().similar(sits));
    CHECK_NEAR(speed_at(down, 0.f), pace, .1f);
    CHECK_NEAR(speed_at(up, up.duration() - .002f), pace, .1f);
    CHECK(speed_at(down, down.duration() - .002f) < .1f && speed_at(up, 0.f) < .1f);

    Nav::Touch whole = down;
    whole.go(down.duration());
    CHECK(whole.over() && whole.place().similar(sits));
}

TEST(nav_flight, an_attack_dives_strikes_and_comes_up)
{
    for (const Fvector& begins : {Fvector{0.f, 12.f, 60.f}, Fvector{4.f, 3.f, 2.f}, Fvector{-90.f, 40.f, 0.f}})
        for (const float runs : {0.f, 4.f})
        {
            FlightBody body;
            body.model = bird_model();
            body.place(begins, 0.f, 0.f, 6.f);
            Stoop stoop({.height = 14.f, .angle = deg2rad(40.f), .reach = 2.f, .speed = 18.f});
            Stoop::Prey prey{{0.f, 1.f, 0.f}, {runs, 0.f, 0.f}};
            float fastest = 0.f, lowest = flt_max;
            u32 strikes = 0;
            for (u32 i = 0; i < 3000 && stoop.phase() != Stoop::Phase::Over; ++i)
            {
                prey.position.mad(prey.velocity, FlightBody::step_time);
                body.step(stoop.order(body.model, body.now(), prey));
                strikes += stoop.take_strike();
                if (stoop.phase() > Stoop::Phase::Turn)
                    lowest = std::min(lowest, body.now().position.y);
                fastest = std::max(fastest, body.now().speed);
            }
            CHECK(stoop.phase() == Stoop::Phase::Over);
            CHECK(strikes == 1, "%u strikes from %f m, the prey at %f m/s", strikes, begins.magnitude(), runs);
            CHECK(fastest > body.model.fastest + 2.f, "%f m/s", fastest);
            CHECK(lowest > .3f, "%f m over the ground", lowest);
            CHECK(body.now().position.y > prey.position.y + 10.f, "%f", body.now().position.y);
        }
}

TEST(nav_flight, it_leaves_the_line_of_a_threat)
{
    const Fvector at{10.f, 20.f, 10.f}, threat{10.f, 0.f, -30.f};
    for (const float side : {-1.f, 1.f})
    {
        const Fvector aside = Fvector().sub(Nav::place_aside(at, {side, 0.f, .2f}, threat, 10.f), at);
        CHECK_NEAR(aside.magnitude(), 10.f, .01f);
        CHECK(aside.x * side > 5.f && aside.z > 0.f, "%f, %f", aside.x, aside.z);
    }
}
