// Copyright (c) 2026 Grizzly
// Released under the MIT licence, see License.txt
#include "xrCore/xrCore.h"
#include "Layers/Vulkan/Render/BoneSet.h"

#include "check.h"

TEST(render, bone_set_counts_past_a_word)
{
    for (const u32 bones : {1u, 63u, 64u, 65u, 128u, 200u, 256u, 300u})
    {
        xray::render::BoneSet shown;
        for (u32 bone = 0; bone < bones; ++bone)
            shown.set(bone, true);
        CHECK(shown.count(bones) == bones, "%u bones", bones);
        shown.set(0, false);
        CHECK(shown.count(bones) == bones - 1, "%u bones, one hidden", bones);
        CHECK(!shown.test(0) && (bones <= 64 || shown.test(64)), "%u bones: the first is not the sixty-fifth", bones);
    }
}
