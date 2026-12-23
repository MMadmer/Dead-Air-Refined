// Copyright (c) 2026 Grizzly
// Released under the MIT licence, see License.txt
#include "xrCore/xrCore.h"
#include "Layers/Vulkan/Render/BoneSet.h"
#include "Layers/Vulkan/Render/SkinVertex.h"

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

TEST(render, skin_weights_are_one_in_sum)
{
    using namespace xray::render;
    const u16 bones[4]{7, 200, 31, 5};
    const float cases[][3]{{0.f, 0.f, 0.f}, {1.f, 0.f, 0.f}, {0.333f, 0.333f, 0.333f}, {0.7f, 0.5f, 0.2f}, {-0.1f, 0.4f, 0.4f}};
    for (const auto& weights : cases)
    {
        for (u32 links = 1; links <= kSkinLinks; ++links)
        {
            SkinVertex v{};
            skin_set_links(v, bones, weights, links);
            const u32 sum = u32(v.weight[0]) + v.weight[1] + v.weight[2] + v.weight[3];
            CHECK(sum == 65535, "%u links from %.3f %.3f %.3f: %u", links, weights[0], weights[1], weights[2], sum);
            for (u32 i = links; i < kSkinLinks; ++i)
                CHECK(!v.weight[i] && v.bone[i] == bones[0], "%u links: link %u is not in use", links, i);
        }
    }
}

TEST(render, skin_position_blends_the_bones)
{
    using namespace xray::render;
    Fmatrix pose[2];
    pose[0].translate(2.f, 0.f, 0.f);
    pose[1].rotateY(PI_DIV_2);
    const u16 bones[4]{0, 1};
    const float weights[4]{0.25f};
    SkinVertex v{};
    v.P.set(1.f, 2.f, 3.f);
    skin_set_links(v, bones, weights, 2);
    Fvector first, second, wanted;
    pose[0].transform_tiny(first, v.P);
    pose[1].transform_tiny(second, v.P);
    wanted.lerp(second, first, 0.25f);
    const Fvector got = skin_position(v, [&](u16 bone) -> const Fmatrix& { return pose[bone]; });
    CHECK(got.distance_to(wanted) < 1e-4f, "%.4f %.4f %.4f", got.x, got.y, got.z);
}

TEST(render, skin_frame_keeps_its_directions)
{
    using namespace xray::render;
    const Fvector frame[3]{{1.f, 0.f, 0.f}, {0.f, 0.6f, -0.8f}, {0.f, 1.6f, 1.2f}};
    u32 packed[3];
    skin_pack_frame(frame, packed);
    for (u32 i = 0; i < 3; ++i)
    {
        const auto axis = [&](u32 shift) { return float((packed[i] >> shift) & 1023u) * 2.f / 1023.f - 1.f; };
        Fvector got{axis(20), axis(10), axis(0)}, wanted = frame[i];
        wanted.div(1.6f);
        CHECK(got.distance_to(wanted) < 3e-3f, "%u: %.4f %.4f %.4f", i, got.x, got.y, got.z);
    }
}
