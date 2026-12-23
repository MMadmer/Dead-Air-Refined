// Copyright (c) 2026 Grizzly
// Released under the MIT licence, see License.txt
#include "xrCore/xrCore.h"
#include "Layers/Vulkan/Render/BoneSet.h"
#include "Layers/Vulkan/Render/SectorVolume.h"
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

namespace
{
// Rooms four metres long in a row along x, the walls between them at x = 4, 8, 12..., each with a door a metre wide and
// two high at z = 0.
struct RoomRow
{
    u16 rooms;

    template <typename Visit>
    void operator()(u16 room, Visit&& visit) const
    {
        for (const bool ahead : {false, true})
        {
            if (ahead ? room + 1 >= rooms : !room)
                continue;
            const float x = 4.f * (ahead ? room + 1 : room);
            const Fvector door[4]{{x, 0.f, -0.5f}, {x, 2.f, -0.5f}, {x, 2.f, 0.5f}, {x, 0.f, 0.5f}};
            visit(xray::render::PortalSide{door, Fvector{1.f, 0.f, 0.f}, Fsphere{Fvector{x, 1.f, 0.f}, 1.2f},
                u16(ahead ? room + 1 : room - 1)});
        }
    }
};

SectorSet sectors_of(const RoomRow& row, u16 seed, const Fvector& p, float r)
{
    SectorSet set;
    set.add(seed);
    xray::render::flood_sectors(set, Fsphere{p, r}, row);
    return set;
}
} // namespace

TEST(render, a_thing_is_in_the_rooms_it_reaches_into)
{
    const RoomRow row{4};
    const SectorSet inside = sectors_of(row, 0, {2.f, 1.f, 0.f}, 1.f);
    CHECK(inside.holds(0) && inside.size() == 1, "in the middle of a room: %u rooms", inside.size());
    const SectorSet doorway = sectors_of(row, 0, {3.8f, 1.f, 0.f}, 0.5f);
    CHECK(doorway.holds(0) && doorway.holds(1) && doorway.size() == 2, "in a doorway: %u rooms", doorway.size());
    const SectorSet wall = sectors_of(row, 0, {3.8f, 1.f, 3.f}, 0.5f);
    CHECK(wall.size() == 1, "at the wall beside the door: %u rooms", wall.size());
    const SectorSet corner = sectors_of(row, 0, {3.8f, 1.f, 0.9f}, 0.5f);
    CHECK(corner.holds(1), "by the door's side, an elbow in it");
    const SectorSet beam = sectors_of(row, 1, {6.f, 1.f, 0.f}, 2.5f);
    CHECK(beam.holds(0) && beam.holds(1) && beam.holds(2) && !beam.holds(3), "through two doors: %u rooms", beam.size());
}

TEST(render, a_thing_in_too_many_rooms_is_in_all)
{
    const SectorSet set = sectors_of(RoomRow{30}, 15, {62.f, 1.f, 0.f}, 40.f);
    CHECK(set.everywhere() && set.holds(29), "%u rooms", set.size());
    SectorSet none;
    none.add(IRender_Sector::INVALID_SECTOR_ID);
    CHECK(!none.size() && !none.everywhere(), "no sector is not one");
}

TEST(render, a_way_leads_through_the_doors_it_passes)
{
    using xray::render::sector_after;
    const RoomRow row{4};
    CHECK(sector_after(0, {3.f, 1.f, 0.f}, {5.f, 1.f, 0.f}, row) == 1, "through a door");
    CHECK(sector_after(1, {5.f, 1.f, 0.f}, {3.f, 1.f, 0.f}, row) == 0, "and back");
    CHECK(sector_after(0, {3.f, 1.f, 3.f}, {5.f, 1.f, 3.f}, row) == 0, "not through the wall");
    CHECK(sector_after(0, {1.f, 1.f, 0.f}, {14.f, 1.f, 0.2f}, row) == 3, "through three doors at once");
    CHECK(sector_after(3, {13.f, 1.f, 0.f}, {13.f, 1.f, 0.f}, row) == 3, "standing still");
}

TEST(render, what_a_thing_reaches_in_a_straight_line_is_in_its_set)
{
    tests::Random random{0x5EC7};
    const RoomRow row{6};
    for (u32 i = 0; i < 4000; ++i)
    {
        const Fvector p{random(0.1f, 23.9f), random(0.f, 3.f), random(-2.f, 2.f)};
        const float r = random(0.1f, 6.f);
        const u16 room = u16(p.x / 4.f);
        const SectorSet set = sectors_of(row, room, p, r);
        const float turn = random(0.f, PI_MUL_2), rise = random(-1.f, 1.f), reach = r - 0.06f;
        const Fvector to = Fvector().mad(p, Fvector{_cos(turn), rise, _sin(turn)}.normalize(), reach);
        const u16 there = xray::render::sector_after(room, p, to, row);
        CHECK(set.holds(there), "from room %u at %.2f %.2f %.2f, reach %.2f: room %u is missing", room, VPUSH(p), r, there);
    }
}
