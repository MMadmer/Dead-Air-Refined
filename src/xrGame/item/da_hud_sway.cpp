// Copyright (c) 2026 Grizzly
// Released under the MIT licence, see License.txt

#include "StdAfx.h"
#include "item/da_hud_sway.h"
#include "xrCore/Tuning.h"
#include "xrEngine/Accessibility.h"

#include <numbers>
#include <utility>

namespace
{
struct HandsSway
{
    // A section may say anything of the delay; the springs stay those of hands.
    float least_speed, least_rate, most_rate;
    float given_back, hang, most_gained;
    float felt_landing, dip_per_speed, most_dip, nod;
    float sights_reach;

    void Read(const Tuning::Section& in)
    {
        in(least_speed, "least_speed", 0.01f);
        in(least_rate, "least_rate", 0.1f);
        in(most_rate, "most_rate", 0.1f);
        in(given_back, "given_back");
        in(hang, "hang");
        in(most_gained, "most_gained", 0.f);
        in(felt_landing, "felt_landing");
        in(dip_per_speed, "dip_per_speed");
        in(most_dip, "most_dip");
        in(nod, "nod");
        in(sights_reach, "sights_reach", 0.01f);
    }
};
const Tuning::Table<HandsSway> g_hands_sway{"engine_hands_sway"};

// The speed that takes a spring at rest as far as one metre, or radian, before it comes back.
float kick_of(const float rate) { return rate * std::numbers::e_v<float>; }
} // namespace

void hud_move(Fmatrix& hands, const hud_offset& by)
{
    Fmatrix offset, axis;
    offset.rotateX(by.turn.x);
    axis.rotateY(by.turn.y);
    offset.mulA_43(axis);
    axis.rotateZ(by.turn.z);
    offset.mulA_43(axis);
    offset.translate_over(by.place);
    hands.mulB_43(offset);
}

void hud_sources::take(
    const Fmatrix& view, const hud_body& body, const hud_follow& follow, const float aim, const float seconds)
{
    const HandsSway& sway = *g_hands_sway;
    const float sights = clampr(aim, 0.f, 1.f), hip = 1.f - sights;
    const float speed = _max(follow.speed, sway.least_speed);
    // Critically damped, it is as late as the share that is made up in a second tells.
    m_rate = clampr(2.f * speed, sway.least_rate, sway.most_rate);
    m_seconds = seconds;
    m_goal = m_push = {};
    m_first = !std::exchange(m_known, true);
    const Fvector looked = std::exchange(m_look, view.k);
    const Fvector went = std::exchange(m_velocity, body.velocity);
    if (m_first || seconds <= 0.f)
        return;

    const auto in_view = [&view](const Fvector& way) {
        return Fvector{way.dotproduct(view.i), way.dotproduct(view.j), way.dotproduct(view.k)};
    };

    Fvector behind = in_view(Fvector().sub(view.k, looked));
    behind.z = 0.f;
    behind.div(seconds * speed);
    if (const float length = behind.magnitude(); length > 1.f)
        behind.div(length);
    m_goal.place.mul(behind, follow.reach);

    // The eyes go to the same side in the left-handed mode, whose view is mirrored.
    const float side = Fvector().crossproduct(view.j, view.k).dotproduct(view.i) < 0.f ? -1.f : 1.f;
    m_goal.place.x += side * sway.given_back * hip * body.stride * _cos(body.step);
    m_goal.place.y -= sway.given_back * hip * body.stride * _abs(_sin(body.step));

    Fvector gained = Fvector().sub(body.velocity, went);
    if (const float much = gained.magnitude(); much > sway.most_gained)
        gained.mul(sway.most_gained / much);
    m_push.place.mul(in_view(gained), -sway.hang * hip * kick_of(m_rate));

    if (body.landed > sway.felt_landing)
    {
        const float dip = _min((body.landed - sway.felt_landing) * sway.dip_per_speed, sway.most_dip) * hip;
        m_push.place.y -= dip * kick_of(m_rate);
        m_push.turn.x += dip * sway.nod * kick_of(m_rate);
    }
}

void hud_sway::step(const hud_sources& sources, const hud_offset& rest)
{
    m_rest = rest;
    if (sources.m_first)
    {
        m_place = {.value = rest.place};
        m_turn = {.value = rest.turn};
        return;
    }

    const auto go = [&](springs::State<Fvector>& state, const Fvector& stands, const Fvector& goal, const Fvector& push) {
        state.speed.add(push);
        springs::swing(state, Fvector().add(stands, goal), sources.m_rate / PI_MUL_2, 1.f, sources.m_seconds);
    };
    go(m_place, rest.place, sources.m_goal.place, sources.m_push.place);
    go(m_turn, rest.turn, sources.m_goal.turn, sources.m_push.turn);
}

hud_offset hud_sway::offset(const float aim) const
{
    const float sights = clampr(aim, 0.f, 1.f), hip = 1.f - sights;
    // The player may have asked for less of it, or for none.
    const float left = g_accessibility.hands_sway;
    const Fvector swung = Fvector().sub(m_place.value, m_rest.place).mul(left);
    const Fvector place = Fvector().add(m_rest.place, swung);
    const Fvector turn = Fvector().sub(m_turn.value, m_rest.turn).mul(left).add(m_rest.turn);

    hud_offset moved;
    moved.place.set(place.x * hip, place.y * hip, swung.z + m_rest.place.z * hip);
    moved.turn.mul(turn, hip);
    moved.turn.x -= swung.y / g_hands_sway->sights_reach * sights;
    moved.turn.y += swung.x / g_hands_sway->sights_reach * sights;
    return moved;
}
