// Copyright (c) 2026 Grizzly
// Released under the MIT licence, see License.txt
#include "stdafx.h"
#include "Service.h"

#include "Ground.h"

#include "xrCore/Tuning.h"

#include <bit>
#include <cmath>

namespace crowd
{
namespace
{
constexpr u32 none = Nav::Floor::None;

// configs\engine\crowds.ltx
struct BodyRules
{
    float storey, ahead; // metres up or down, and seconds
    u32 told_for;        // ticks

    void Read(const Tuning::Section& in)
    {
        in(storey, "storey");
        in(ahead, "ahead");
        in(told_for, "told_for", 1);
    }
};
const Tuning::Table<BodyRules> g_bodies{"engine_crowds_bodies"};

// The columns of a question, a lane at a time.
class Reader
{
    const effects::Question& m_question;

public:
    explicit Reader(const effects::Question& question) : m_question(question) {}

    template <typename Answer>
    void each(const Answer& answer) const
    {
        for (u32 lane = 0; lane < m_question.lanes; ++lane)
            if (m_question.asked[lane])
                answer(lane);
    }
    float number(const u32 column, const u32 lane) const { return m_question.arguments[column][lane]; }
    u32 whole(const u32 column, const u32 lane) const { return std::bit_cast<u32>(number(column, lane)); }
    Fvector vector(const u32 column, const u32 lane) const { return {number(column, lane), number(column + 1, lane), number(column + 2, lane)}; }
    bool wants(const u32 column) const { return m_question.answers[column] != nullptr; }
    void put(const u32 column, const u32 lane, const float value) const
    {
        if (float* const answers = m_question.answers[column])
            answers[lane] = value;
    }
    void put(const u32 column, const u32 lane, const u32 value) const { put(column, lane, std::bit_cast<float>(value)); }
    void put(const u32 column, const u32 lane, const bool value) const { put(column, lane, value ? ~0u : 0u); }
    void put(const u32 column, const u32 lane, const Fvector& value) const
    {
        for (u32 axis = 0; axis < 3; ++axis)
            put(column + axis, lane, value[axis]);
    }
};

// To the effects 0 is no node.
constexpr u32 told(const u32 node) { return node == none ? 0 : node + 1; }
constexpr u32 untold(const u32 node) { return node ? node - 1 : none; }
} // namespace

void Service::stand_on(std::unique_ptr<const Nav::Floor> floor)
{
    m_ways.stand_on(floor.get());
    m_floor = std::move(floor);
}

void Service::leave()
{
    stand_on(nullptr);
    m_places.clear();
    m_lanes.clear();
    m_bodies.clear();
}

void Service::want_bodies() const { m_bodies_wanted.store(g_bodies->told_for, std::memory_order_relaxed); }

void Service::begin_tick(const float seconds)
{
    if (const u32 left = m_bodies_wanted.load(std::memory_order_relaxed))
        m_bodies_wanted.store(left - 1, std::memory_order_relaxed);
    m_ways.finish_growing();
    m_places.pass(seconds);
}

void Service::end_tick() { m_ways.begin_to_grow(); }

void Service::find_node(const effects::Question& question) const
{
    leave_unanswered(question);
    if (!m_floor)
        return;
    const Reader ask(question);
    ask.each([&](const u32 lane) {
        const Stand here = stand(*m_floor, untold(ask.whole(3, lane)), ask.vector(0, lane));
        ask.put(0, lane, told(here.node));
        ask.put(1, lane, here.place);
        if (ask.wants(4) || ask.wants(5) || ask.wants(6))
            ask.put(4, lane, here.node == none ? Fvector{0, 1, 0} : normal_at(*m_floor, here.node, here.place));
        ask.put(7, lane, here.is_open);
    });
}

void Service::lead(const effects::Question& question) const
{
    leave_unanswered(question);
    const Reader ask(question);
    if (!m_floor)
    {
        ask.each([&](const u32 lane) { ask.put(3, lane, -1.f); });
        return;
    }
    std::vector<Ways::Wish> wishes;
    // Most of a page go to one place.
    Fvector goal{};
    u32 goal_node = none;
    bool is_known = false;
    ask.each([&](const u32 lane) {
        const Fvector to = ask.vector(0, lane), place = ask.vector(3, lane);
        if (!is_known || to.x != goal.x || to.y != goal.y || to.z != goal.z)
        {
            goal = to;
            goal_node = _valid(goal) ? m_floor->node_under(goal) : none;
            is_known = true;
        }
        u32 node = untold(ask.whole(6, lane));
        if (node == none || !m_floor->holds(node))
            node = _valid(place) ? m_floor->node_under(place) : none;
        const Lead found = m_ways.lead(goal, goal_node, place, node, wishes);
        ask.put(0, lane, found.way);
        ask.put(3, lane, found.left);
    });
    m_ways.wish(wishes);
}

void Service::feel_crowding(const effects::Question& question) const
{
    leave_unanswered(question);
    want_bodies();
    const float storey = g_bodies->storey, ahead = g_bodies->ahead;
    const Reader ask(question);
    if (m_bodies.empty())
        return;
    ask.each([&](const u32 lane) {
        const Fvector place = ask.vector(0, lane);
        const float radius = ask.number(3, lane);
        Fvector push{0, 0, 0};
        for (const Body& body : m_bodies)
        {
            const float room = body.radius + radius;
            if (std::abs(body.place.y - place.y) > storey)
                continue;
            // Where it comes nearest within the next moment.
            const Fvector way{body.velocity.x * ahead, 0, body.velocity.z * ahead};
            Fvector out{place.x - body.place.x, 0, place.z - body.place.z};
            const float length = way.square_magnitude();
            out.mad(way, -(length > 0 ? std::clamp(out.dotproduct(way) / length, 0.f, 1.f) : 0.f));
            const float distance = out.magnitude();
            if (distance < room && distance > 0.001f)
                push.mad(out, (1 - distance / room) / distance);
        }
        ask.put(0, lane, push);
    });
}

void Service::go_along(const effects::Question& question) const
{
    leave_unanswered(question);
    const Reader ask(question);
    ask.each([&](const u32 lane) {
        const Lanes::Spot spot = m_lanes.along(ask.whole(0, lane), ask.number(1, lane), ask.whole(2, lane));
        ask.put(0, lane, spot.position);
        ask.put(3, lane, spot.way);
        ask.put(6, lane, spot.length);
        ask.put(7, lane, spot.next);
        ask.put(8, lane, spot.goes_on);
    });
}

void Service::find_lane(const effects::Question& question) const
{
    leave_unanswered(question);
    const Reader ask(question);
    ask.each([&](const u32 lane) {
        const Lanes::Near near = m_lanes.nearest(ask.whole(0, lane), ask.vector(1, lane), ask.number(4, lane));
        ask.put(0, lane, near.lane);
        ask.put(1, lane, near.at);
    });
}

void Service::take_place(const effects::Question& question) const
{
    leave_unanswered(question);
    const Reader ask(question);
    ask.each([&](const u32 lane) { ask.put(0, lane, m_places.take(ask.whole(0, lane), ask.vector(1, lane), ask.number(4, lane))); });
}

void Service::hold_place(const effects::Question& question) const
{
    leave_unanswered(question);
    const Reader ask(question);
    ask.each([&](const u32 lane) {
        const Places::Place* const place = m_places.hold(ask.whole(0, lane));
        ask.put(0, lane, place != nullptr);
        if (!place)
            return;
        ask.put(1, lane, place->position);
        ask.put(4, lane, place->way);
    });
}

void Service::leave_place(const effects::Question& question) const
{
    const Reader ask(question);
    ask.each([&](const u32 lane) { m_places.leave(ask.whole(0, lane)); });
}
} // namespace crowd
