// Copyright (c) 2026 Grizzly
// Released under the MIT licence, see License.txt
//
// The model of the player in a motion of the whole body: a roll, a vault, a slide. The pose lies over whatever its motions
// have, so it is the same with any outfit; what is made from that pose, his shadow first of all, moves with it.
#pragma once

#include "xrCore/Animation/PoseLayers.h"

class CIKLimbsController;
class IKinematics;
struct BodyPose;

class PosedBody
{
public:
    // How far ahead of the feet of `body` its hips are now, metres.
    static float Ahead(IKinematics& skeleton, const Fmatrix& model, const Fmatrix& body);
    // The way from its hips to its neck, in the world.
    static Fvector NeckOverHips(IKinematics& skeleton, const Fmatrix& model);
    // `body` is the place the pose is told from and looks the way of the motion, `model` is the place of the model. `weight`
    // is the share of the pose, the rest is the motions'.
    void Show(IKinematics& skeleton, CIKLimbsController* limbs, const Fmatrix& model, const Fmatrix& body,
        const BodyPose& pose, float weight = 1.f);
    // The motions have all of it back.
    void Leave(IKinematics* skeleton, CIKLimbsController* limbs);

private:
    void Declare(IKinematics& skeleton);

    // The chain from the hips up, the head with it.
    static constexpr size_t back_bones = 5;
    // `below` leads into the bone it hangs on, `stand` is its own place in the body that stands.
    struct Vertebra
    {
        poses::LayerId layer{};
        Fmatrix below{Fidentity}, stand{Fidentity};
    };
    bool m_shown{};
    poses::LayerId m_hips{};
    Vertebra m_back[back_bones];
    // How the hips and the feet are turned when the body stands.
    Fmatrix m_hips_stand{Fidentity}, m_feet_stand[2]{Fidentity, Fidentity};
};
