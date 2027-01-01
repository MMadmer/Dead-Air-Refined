// Copyright (c) 2026 Grizzly
// Released under the MIT licence, see License.txt
#include "stdafx.h"
#include "FarRules.h"

#include <algorithm>
#include <cmath>

namespace crowd::far_life
{
// The data of the far squads (configs\engine\far_squads.ltx).
namespace
{
struct FarShown
{
    std::array<u32, 4> figures, lights;
    std::array<float, 4> farthest;

    void Read(const Tuning::Section& in)
    {
        in(figures, "figures");
        in(farthest, "farthest");
        in(lights, "lights");
    }
};
const Tuning::Table<FarShown> g_far_shown{"engine_far_squads"};

struct FarPace
{
    std::array<float, 3> person, beast;

    void Read(const Tuning::Section& in)
    {
        in(person, "person");
        in(beast, "beast");
    }
};
const Tuning::Table<FarPace> g_far_pace{"engine_far_squads_pace"};

struct FarGait
{
    float reluctance, stands, walks, strides;
    Fvector2 walk_rate, stride_rate, run_rate;

    void Read(const Tuning::Section& in)
    {
        in(reluctance, "reluctance");
        in(stands, "stands");
        in(walks, "walks");
        in(strides, "strides");
        in(walk_rate, "walk_rate", 0.f, flt_max);
        in(stride_rate, "stride_rate", 0.f, flt_max);
        in(run_rate, "run_rate", 0.f, flt_max);
    }
};
const Tuning::Table<FarGait> g_far_gait{"engine_far_squads_gait"};

struct FarComing
{
    float jump, followed, spare, slowest, early;

    void Read(const Tuning::Section& in)
    {
        in(jump, "jump");
        in(followed, "followed");
        in(spare, "spare");
        in(slowest, "slowest", EPS);
        in(early, "early");
    }
};
const Tuning::Table<FarComing> g_far_coming{"engine_far_squads_coming"};

struct FarTorch
{
    float beside, behind, width;

    void Read(const Tuning::Section& in)
    {
        in(beside, "beside");
        in(behind, "behind");
        in(width, "width", EPS);
    }
};
const Tuning::Table<FarTorch> g_far_torch{"engine_far_squads_torch"};
} // namespace

Limits limits(const int quality)
{
    const size_t level = size_t(std::clamp(quality, 0, 3));
    return {g_far_shown->figures[level], g_far_shown->farthest[level], g_far_shown->lights[level]};
}

Paces paces(const Kind kind)
{
    const std::array<float, 3>& of_kind = kind == Kind::Person ? g_far_pace->person : g_far_pace->beast;
    return {of_kind[0], of_kind[1], of_kind[2]};
}

Gait gait(const Look& look, const float speed, const Gait::Kind now)
{
    const FarGait& rules = *g_far_gait;
    // Up to the speed he does this at, a little farther if he does it already.
    const auto is_up_to = [&](const Gait::Kind kind, const float limit) { return speed <= (now == kind ? limit * rules.reluctance : limit); };
    const auto at_rate = [&](const Gait::Kind kind, const float of, const Fvector2& rate) {
        return Gait{kind, std::clamp(speed / of, rate.x, rate.y)};
    };
    if (look.walk <= 0 || is_up_to(Gait::Stands, rules.stands))
        return {};
    const bool has_stride = look.stride > look.walk;
    if (is_up_to(Gait::Walks, look.walk * rules.walks) || (!has_stride && look.run <= 0))
        return at_rate(Gait::Walks, look.walk, rules.walk_rate);
    if (has_stride && (is_up_to(Gait::Strides, look.stride * rules.strides) || look.run <= 0))
        return at_rate(Gait::Strides, look.stride, rules.stride_rate);
    return at_rate(Gait::Runs, look.run, rules.run_rate);
}

void Player::go_on(const Fvector& here, const float online, const float dt)
{
    const float jump = g_far_coming->jump;
    if (dt > 0)
    {
        const Fvector velocity = Fvector().sub(here, m_place).div(dt);
        if (!m_is_known || velocity.square_magnitude() > jump * jump)
            m_velocity.set(0, 0, 0);
        else
            m_velocity.lerp(m_velocity, velocity, std::min(dt * g_far_coming->followed, 1.f));
        m_is_known = true;
        m_place = here;
    }
    m_online = online;
}

float Player::seconds_to(const Fvector& there) const
{
    const FarComing& rules = *g_far_coming;
    const Fvector way = Fvector().sub(there, m_place);
    const float distance = way.magnitude(), left = distance - m_online - rules.spare;
    return left <= 0 ? 0.f : std::max(left / std::max(m_velocity.dotproduct(way) / distance, rules.slowest) - rules.early, 0.f);
}

bool FarFire::burns(const bool has_people, const bool is_put_out, const float dt)
{
    const float kindling = g_far_manners->kindling;
    m_warm = has_people && !is_put_out ? std::min(m_warm + dt, kindling) : 0;
    return m_warm >= kindling;
}

float facing(const float cosine)
{
    const float share = std::clamp((cosine + g_far_torch->behind) / g_far_torch->width, 0.f, 1.f);
    const float beside = g_far_torch->beside;
    return beside + (1 - beside) * share * share * (3 - 2 * share);
}

float lot(const u32 number, const u32 of_what)
{
    u32 mixed = (number + 1) * 0x9e3779b1u ^ (of_what + 1) * 0x85ebca77u;
    mixed = (mixed ^ mixed >> 15) * 0xc2b2ae3du;
    return float((mixed ^ mixed >> 13) & 0xffff) / 65536.f;
}
} // namespace crowd::far_life
