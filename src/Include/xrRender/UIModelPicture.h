// Copyright (c) 2026 Grizzly
// Released under the MIT licence, see License.txt
#pragma once

#include "xrCore/Animation/BoneSet.h"
#include "xrCore/xrCore.h"

// A model drawn into a picture of the interface (IUIRender::DrawModelPicture).
struct UIModelPicture
{
    shared_str visual; // as a section's "visual" names it
    BoneSet bones{BoneSet::all()}; // to show, of those the model has
    bool gun{}; // seen from its side, the barrel to the right; any other model is turned by its own shape
    bool turned{}; // `rotation` in place of the pose its shape gives
    // Degrees from the side view above: heading turns the right end to the viewer, pitch the top, bank clockwise.
    Fvector rotation{};
    float scale{1.f}; // of the size that fits the picture
    Fvector2 offset{}; // shares of the picture, right and down
};
