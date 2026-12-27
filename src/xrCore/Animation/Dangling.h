// Copyright (c) 2026 Grizzly
// Released under the MIT licence, see License.txt
//
// Bones that hang on a body and that no muscle holds: a tail, an ear, a pouch, a hose. Each is a pendulum on a spring that
// draws it to where the motions have it. What moves it is the acceleration of the body in the world, a turn of the body
// included, and the weight, where the motions do not show it already. The turns come over the motions.
#pragma once

#include "xrCore/Animation/Springs.h"
#include "xrCore/xrCore.h"

#include <span>

namespace dangling
{
constexpr u16 on_the_body = u16(-1);

// Lengths are metres, angles are radians, directions are in the axes of the bone.
struct Link
{
    u16 over{on_the_body}; // the link it hangs on: an earlier one of the list
    Fvector arm{}; // from the joint to the middle of all that hangs on it
    Fvector away{}; // the unit vector away from what it lies against, across the arm; zero when it is free to all sides
    Fvector down{}; // the unit vector to the ground as the skeleton is bound
    Fmatrix bound{Fidentity}; // about its parent, as the skeleton is bound
    float frequency{3.f}; // swings a second
    float damping{0.35f}; // 1 does not swing back
    float most{0.3f}; // no further than this from where the motions have it
    float share{1.f}; // how much of what moves it is its own: the other links of a chain take the rest
};

struct Shown
{
    Fmatrix on{Fidentity}; // the bone it hangs on, in the world: only of a link on the body
    Fmatrix about{Fidentity}; // the bone about its parent by the motions alone
};

class Swings
{
public:
    void set(std::span<const Link> links);
    // What it was moved by is forgotten: from the next frame on everything begins at rest.
    void forget() { m_frames = 0; }
    // Once a frame, of every link; `up` is that of the body in the world. A jump of the body or a long frame forgets too.
    void move(std::span<const Shown> shown, const Fvector& up, float seconds);

    size_t size() const { return m_hung.size(); }
    // About the axes of the bone, over what the motions show.
    const Fmatrix& turn(const size_t link) const { return m_hung[link].turn; }

private:
    struct Hung
    {
        Link link;
        springs::State<Fvector> swung; // the turn as an axis by its angle
        Fvector middle{}, speed{}; // in the world, as if it did not swing
        Fvector given{}; // what the turn was made of
        Fmatrix turn{Fidentity};
        Fmatrix place{Fidentity}; // in the world, with the turn
    };

    bool goes_on(std::span<const Shown> shown, float seconds) const;

    xr_vector<Hung> m_hung;
    u32 m_frames{}; // that go on from one another: the first tells a place, the second a speed
};
} // namespace dangling
