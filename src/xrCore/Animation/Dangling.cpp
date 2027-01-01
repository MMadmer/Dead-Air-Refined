// Copyright (c) 2026 Grizzly
// Released under the MIT licence, see License.txt

#include "stdafx.h"

#include "xrCore/Animation/Dangling.h"
#include "xrCore/Tuning.h"

#include <algorithm>
#include <cmath>

namespace dangling
{
namespace
{
constexpr float gravity = 9.81f;

// configs\engine\dangling_parts.ltx
struct SwingRules
{
    float longest_step, longest_frame;
    float speed_follows, most_acceleration;
    float least_arm;
    float taken_freely, towards_the_body;
    float moved_by_motion, share_over_motion;
    float unseen;

    void Read(const Tuning::Section& in)
    {
        in(longest_step, "longest_step");
        in(longest_frame, "longest_frame");
        in(speed_follows, "speed_follows");
        in(most_acceleration, "most_acceleration", 0.f);
        in(least_arm, "least_arm", EPS_L);
        in(taken_freely, "taken_freely", 0.f, 1.f);
        in(towards_the_body, "towards_the_body", 0.f, 1.f);
        in(moved_by_motion, "moved_by_motion", 1.f, 180.f);
        moved_by_motion = moved_by_motion * PI / 180.f;
        in(share_over_motion, "share_over_motion");
        in(unseen, "unseen");
    }
};
const Tuning::Table<SwingRules> g_swing{"engine_swinging_parts"};

float moved(const Fmatrix& bound, const Fmatrix& about)
{
    const float cosine =
        (bound.i.dotproduct(about.i) + bound.j.dotproduct(about.j) + bound.k.dotproduct(about.k) - 1.f) * 0.5f;
    return clampr((1.f - cosine) / (1.f - std::cos(g_swing->moved_by_motion)), 0.f, 1.f);
}

// The angle as it is while there is room, then less and less of it: the edge of the cone is never reached.
void keep_in_cone(Fvector& angle, const Link& link)
{
    const float size = angle.magnitude();
    if (size < EPS_S)
        return;

    Fvector goes; // the way of the middle of the link
    goes.crossproduct(angle, link.arm);
    const float against = -goes.dotproduct(link.away) / std::max(size * link.arm.magnitude(), EPS_S);
    const float room = link.most * (1.f - (1.f - g_swing->towards_the_body) * clampr(against, 0.f, 1.f));

    const float freely = room * g_swing->taken_freely;
    if (size > freely)
    {
        const float rest = std::max(room - freely, EPS_S);
        angle.mul((freely + rest * std::tanh((size - freely) / rest)) / size);
    }
}
} // namespace

void Swings::set(const std::span<const Link> links)
{
    m_hung.clear();
    m_hung.reserve(links.size());
    for (const Link& link : links)
    {
        VERIFY(link.over == on_the_body || link.over < m_hung.size());
        m_hung.push_back({.link = link});
    }
    forget();
}

bool Swings::goes_on(const std::span<const Shown> shown, const float seconds) const
{
    if (!m_frames || seconds > g_swing->longest_frame)
        return false;
    for (size_t i = 0; i < m_hung.size(); ++i)
    {
        const Hung& hung = m_hung[i];
        if (hung.link.over != on_the_body)
            continue;
        Fvector middle;
        shown[i].about.transform_tiny(middle, hung.link.arm);
        shown[i].on.transform_tiny(middle);
        if (middle.distance_to(hung.middle) > g_swing->longest_step)
            return false;
    }
    return true;
}

void Swings::move(const std::span<const Shown> shown, const Fvector& up, const float seconds)
{
    VERIFY(shown.size() == m_hung.size());
    if (seconds <= 0.f)
        return;

    const SwingRules& rules = *g_swing;
    const bool goes = goes_on(shown, seconds);
    const float follows = springs::share(rules.speed_follows, seconds);
    for (size_t i = 0; i < m_hung.size(); ++i)
    {
        Hung& hung = m_hung[i];
        const Link& link = hung.link;
        Fmatrix place;
        place.mul_43(link.over == on_the_body ? shown[i].on : m_hung[link.over].place, shown[i].about);
        Fvector middle;
        place.transform_tiny(middle, link.arm);

        // The weight pulls it down from where the pose has the ground already: a bone the motion does not move hangs as it
        // was bound, one the motion moves is right for a body that stands upright.
        const float by_motion = moved(link.bound, shown[i].about);
        Fvector bound_down, ground;
        place.transform_dir(bound_down, link.down);
        ground.lerp(bound_down, Fvector().invert(up), by_motion);
        Fvector pull;
        pull.set(-ground.x, -1.f - ground.y, -ground.z).mul(gravity);

        if (goes)
        {
            Fvector speed;
            speed.sub(middle, hung.middle).div(seconds);
            if (m_frames > 1)
            {
                Fvector gained;
                gained.sub(speed, hung.speed).mul(follows);
                hung.speed.add(gained);
                gained.div(seconds);
                if (const float gains = gained.magnitude(); gains > rules.most_acceleration)
                    gained.mul(rules.most_acceleration / gains);
                pull.sub(gained);
            }
            else
                hung.speed = speed;
        }
        hung.middle = middle;

        const float omega = PI_MUL_2 * link.frequency;
        const float share = link.share * (1.f + (rules.share_over_motion - 1.f) * by_motion);
        const float arm = std::max(link.arm.square_magnitude(), rules.least_arm * rules.least_arm);
        const Fvector in_bone = Fvector().set(pull.dotproduct(place.i), pull.dotproduct(place.j), pull.dotproduct(place.k));
        Fvector goal;
        goal.crossproduct(link.arm, in_bone).mul(share / (arm * omega * omega));
        keep_in_cone(goal, link);

        if (goes)
            springs::swing(hung.swung, goal, link.frequency, link.damping, seconds);
        else
            hung.swung = {.value = goal};

        Fvector angle = hung.swung.value;
        keep_in_cone(angle, link);
        if (angle.distance_to(hung.given) > rules.unseen)
        {
            hung.given = angle;
            const float by = angle.magnitude();
            hung.turn = by > EPS_S ? Fmatrix().rotation(angle.div(by), by) : Fidentity;
        }
        hung.place.mul_43(place, hung.turn);
    }
    m_frames = goes ? std::min(m_frames + 1, 2u) : 1;
}
} // namespace dangling
