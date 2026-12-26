// Copyright (c) 2026 Grizzly
// Released under the MIT licence, see License.txt
//
// A model with bones as effects feel it: points of its skin, where they are in this frame and where they were before.
#pragma once

#include "Include/xrRender/Kinematics.h"
#include "xrEffects/Program/World.h"

class EffectBody final : public effects::Body
{
    const IKinematics* m_model = nullptr;
    std::shared_ptr<const xr_vector<IKinematics::SkinPoint>> m_points;
    std::vector<u16> m_bones;             // those the points hang on
    std::vector<u32> m_shown;             // of the points, those on bones that are shown
    u32 m_shown_stamp = 0;
    std::vector<Fmatrix> m_now, m_before; // of all bones, from the bind pose to the world
    float m_per_second = 0;               // what the way between the two is multiplied by

    void Take(IKinematics& model);

public:
    // The model stands so now, `dt` seconds after the last time.
    void Follow(IKinematics& model, const Fmatrix& place, float dt);
    void feel(const effects::Question& question) const override;
};
