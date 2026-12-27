// Copyright (c) 2026 Grizzly
// Released under the MIT licence, see License.txt

#include "stdafx.h"

#include "xrCore/Animation/Dangling.h"

#include <algorithm>
#include <cmath>

namespace dangling
{
namespace
{
constexpr float gravity = 9.81f;

// A body that went further in one frame did not move there, and one that was not seen for so long moved unseen.
constexpr float longest_step = 1.5f, longest_frame = 0.25f;
// The speed is smoothed at this rate: a motion between two of its keys goes evenly and changes its speed at the key.
constexpr float speed_follows = 25.f;
constexpr float most_acceleration = 25.f;

// The arm of a link whose middle is at the joint: the turn it is given stays finite.
constexpr float least_arm = 0.06f;
// Of the angle a link may take, the part it takes freely, and the part that is left to it towards the body.
constexpr float taken_freely = 0.6f, towards_the_body = 0.25f;

// The motion moves a bone itself once it holds it this far from where it is bound. Its keys show the weight and most of the
// swing then, and the spring adds this share.
constexpr float moved_by_motion = 15.f * PI / 180.f;
constexpr float share_over_motion = 0.45f;

// A turn that changed by less is not made anew.
constexpr float unseen = 2e-4f;

float moved(const Fmatrix& bound, const Fmatrix& about)
{
    const float cosine =
        (bound.i.dotproduct(about.i) + bound.j.dotproduct(about.j) + bound.k.dotproduct(about.k) - 1.f) * 0.5f;
    return clampr((1.f - cosine) / (1.f - std::cos(moved_by_motion)), 0.f, 1.f);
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
    const float room = link.most * (1.f - (1.f - towards_the_body) * clampr(against, 0.f, 1.f));

    const float freely = room * taken_freely;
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
    if (!m_frames || seconds > longest_frame)
        return false;
    for (size_t i = 0; i < m_hung.size(); ++i)
    {
        const Hung& hung = m_hung[i];
        if (hung.link.over != on_the_body)
            continue;
        Fvector middle;
        shown[i].about.transform_tiny(middle, hung.link.arm);
        shown[i].on.transform_tiny(middle);
        if (middle.distance_to(hung.middle) > longest_step)
            return false;
    }
    return true;
}

void Swings::move(const std::span<const Shown> shown, const Fvector& up, const float seconds)
{
    VERIFY(shown.size() == m_hung.size());
    if (seconds <= 0.f)
        return;

    const bool goes = goes_on(shown, seconds);
    const float follows = springs::share(speed_follows, seconds);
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
                if (const float gains = gained.magnitude(); gains > most_acceleration)
                    gained.mul(most_acceleration / gains);
                pull.sub(gained);
            }
            else
                hung.speed = speed;
        }
        hung.middle = middle;

        const float omega = PI_MUL_2 * link.frequency;
        const float share = link.share * (1.f + (share_over_motion - 1.f) * by_motion);
        const float arm = std::max(link.arm.square_magnitude(), least_arm * least_arm);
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
        if (angle.distance_to(hung.given) > unseen)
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
