// Copyright (c) 2026 Grizzly
// Released under the MIT licence, see License.txt
//
// A model with bones as effects feel it: the shapes of its bones, where they are in this frame and where they were before.
#pragma once

#include "xrEffects/Program/World.h"

class IKinematics;

class EffectBody final : public effects::Body
{
    struct Shape
    {
        enum class Kind : u8
        {
            Box,
            Ball,
            Cylinder, // along its z
        } kind;
        u16 bone;
        Fmatrix frame; // its middle and its axes, in the space of the bone
        Fvector half;  // sizes along them
        float area;
    };

    const IKinematics* m_model = nullptr;
    std::vector<Shape> m_shapes;
    std::vector<float> m_until;           // the area of the shapes up to one, its own with it
    std::vector<Fmatrix> m_now, m_before; // of the shapes, in the world
    float m_per_second = 0;               // what the way between the two is multiplied by

    void Take(IKinematics& model);

public:
    // The model stands so now, `dt` seconds after the last time.
    void Follow(IKinematics& model, const Fmatrix& place, float dt);
    void feel(const effects::Question& question) const override;
};
