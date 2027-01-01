// Copyright (c) 2026 Grizzly
// Released under the MIT licence, see License.txt
#pragma once

#include "Include/xrRender/Kinematics.h"

// An animated model that plays no motion stands in its bind pose: without a motion its bones have no keys at all, and every
// bone would fall into the model's root.
inline void HoldBindPose(IKinematics& bones)
{
    xr_vector<Fmatrix> bind;
    bones.LL_GetBindTransform(bind);
    for (u16 i = 0; i < bones.LL_BoneCount(); ++i)
        bones.AddLayer({.bone = i, .kind = poses::LayerKind::ModelPlace, .value = bind[i]});
}
