// Copyright (c) 2026 Grizzly
// Released under the MIT licence, see License.txt
//
// The body of a creature over its motions: it leans into a turn about the ground under it, the spine and the head of one
// that goes on four legs go before the rest of it, the head looks at whom it hunts, and the back stoops to a victim that
// lies under its blow. All of it is layers of the pose:
// the motions and the place of the creature stay as they are.
#pragma once

#include "Include/xrRender/KinematicsAnimated.h"
#include "xrCore/Animation/PoseLayers.h"
#include "xrCore/Animation/Springs.h"

#include <optional>

class IKinematics;

class BodyBend
{
public:
    static constexpr u32 most_parts = 8;

    // What strikes is so far ahead of the feet and so high, and has to come down to another height.
    struct Stoop
    {
        float ahead{}, height{}, wanted{};
    };
    // Angles are in radians and grow to the right of the body.
    struct Wish
    {
        float lean{};
        float way{}; // where it is about to go or to turn
        std::optional<Fvector> look; // from the head to what it looks at, in the space of the model
        std::optional<Stoop> stoop;
    };

    // Another model stands for the creature, or the same one begins anew. Its spine is found by the skeleton, as the motion
    // of a stance holds it.
    void take(IKinematicsAnimated* model, pcstr head, MotionID stance);
    // The head in the space of the model, as the stance holds it.
    const Fvector& head() const { return m_head; }

    void update(const Wish& wish, float seconds);

private:
    // A bone that turns: by which share of the way, of the look and of the stoop.
    struct Part
    {
        poses::LayerId layer{};
        float way{}, look{}, stoop{};
    };

    IKinematics* m_bones{};
    svector<Part, most_parts> m_parts;
    poses::LayerId m_turn{}, m_shift{}; // of the root
    float m_height{}; // of the root over the ground
    Fvector m_head{};
    bool m_four_legs{}; // its spine lies

    springs::State<float> m_lean, m_way, m_aside, m_up, m_stoop;
};
