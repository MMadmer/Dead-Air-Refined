// Copyright (c) 2026 Grizzly
// Released under the MIT licence, see License.txt
//
// How the body of a man who is held stands: every bone as the clip of the kill has it, over whatever his own motions do.
#pragma once

#include "creature/ai/stalker/ai_stalker.h"
#include "xrCore/Animation/PoseLayers.h"

struct CAI_Stalker::HeldBody
{
    // A bone of the clip.
    struct Joint
    {
        poses::LayerId layer{};
        u16 bone{BI_NONE};
        u16 below{u16(-1)}; // the one of the clip it hangs on
    };

    Grip grip;
    float weight{};
    float leaves{}; // seconds until there is nothing of the pose, once he is let go of
    xr_vector<Joint> joints; // in the order of the clip
    xr_vector<Fmatrix> places;
    u16 spine{u16(-1)}, feet[2]{u16(-1), u16(-1)}; // which of the joints they are

    void Declare(IKinematics& skeleton);
    void Show(IKinematics& skeleton, CIKLimbsController* limbs, const Fmatrix& model, float seconds);
    void Leave(IKinematics* skeleton, CIKLimbsController* limbs);
    // In the space of his body.
    Fmatrix WhereIs(u16 joint) const;
};
