#pragma once

#include "xrCore/Animation/Blends.h"

class IKinematicsAnimated;

// What the marks of the legs' motion say of one foot.
class ik_anim_state
{
    bool is_step{};
    bool do_glue{};
    BlendRef current_blend;

public:
    void update(IKinematicsAnimated* K, const BlendRef& b, u16 limb);
    bool step() const { return is_step; }
    bool glue() const { return do_glue; }
    static bool time_step_begin(IKinematicsAnimated* K, const CBlend& B, u16 limb_id, float& time);
};
