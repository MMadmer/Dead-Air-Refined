// Copyright (c) 2026 Grizzly
// Released under the MIT licence, see License.txt

// The arithmetic of the renderer without a device: skinning, the rooms a thing is in, leaves by distance, the record of a draw,
// the places in a buffer and on the pages of the lamps' shadows, the order of a mesh's triangles, the sight of a lamp and
// the places of a frame's targets in memory.

#include "xrCore/xrCore.h"
#include "xrCore/BoneSet.h"
#include "xrCommon/xr_deque.h"
#include "Layers/Vulkan/Backend/ConstantCache.h"
#include "Layers/Vulkan/Backend/ConstantNames.h"
#include "Layers/Vulkan/Backend/SlotBindings.h"
#include "Layers/Vulkan/Backend/StateManager/EditedState.h"
#include "Layers/Vulkan/Core/constant_sets.h"
#include "Layers/Vulkan/Core/descriptor_sets.h"
#include "Layers/Vulkan/Core/memory_ranges.h"
#include "Layers/Vulkan/Core/state_words.h"
#include "Layers/Vulkan/Render/DrawRecord.h"
#include "Layers/Vulkan/Render/FrameTargets.h"
#include "Layers/Vulkan/Render/LampSight.h"
#include "Layers/Vulkan/Render/LeafGroup.h"
#include "Layers/Vulkan/Backend/RangeList.h"
#include "Layers/Vulkan/Render/SectorVolume.h"
#include "Layers/Vulkan/Render/SkinPalettes.h"
#include "Layers/Vulkan/Render/SkinVertex.h"
#include "Layers/Vulkan/Render/SquarePages.h"
#include "Layers/Vulkan/Render/VertexCacheOrder.h"
#include "Layers/Vulkan/Shader/gvk_shader.h"

#include "check.h"

#include <algorithm>
#include <array>
#include <span>
#include <vector>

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

TEST(render, skin_frame_comes_back_from_its_bits)
{
    using namespace xray::render;
    const Fvector frame[3]{{1.f, 0.f, 0.f}, {0.f, -0.6f, 0.8f}, {-0.48f, 0.6f, 0.64f}};
    u32 packed[3];
    skin_pack_frame(frame, packed);
    for (u32 i = 0; i < 3; ++i)
    {
        const Fvector back = skin_unpack_direction(packed[i]);
        CHECK(back.distance_to(frame[i]) < 0.003f, "%u: %.3f %.3f %.3f", i, back.x, back.y, back.z);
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

TEST(render, a_palette_is_written_once_for_all_the_parts_that_read_it)
{
    using namespace xray::render;
    constexpr u64 bone_bytes = 3 * sizeof(Fvector4);
    SkinPalettes palettes;
    const auto add = [&](u32 bones, float x) {
        xr_vector<Fmatrix> pose(bones);
        for (u32 i = 0; i < bones; ++i)
            pose[i].translate(x + float(i), 0.f, 0.f);
        return palettes.add(pose);
    };
    // What a flush writes for the parts, each with its palette of this frame and of the previous one: a bone by its x.
    using Parts = std::vector<std::array<u32, 2>>;
    const auto flush = [&](const Parts& parts) {
        palettes.begin_flush();
        for (const auto& [now, previous] : parts)
        {
            palettes.place(now);
            palettes.place(previous);
        }
        std::vector<Fvector4> memory(size_t(palettes.placed_bytes() / sizeof(Fvector4)));
        palettes.write(memory.data());
        std::vector<float> bones;
        for (size_t row = 0; row < memory.size(); row += 3)
            bones.push_back(memory[row].w);
        return bones;
    };

    const u32 body = add(3, 10.f), body_previous = add(3, 20.f);
    add(5, 30.f); // no part of the flushes below reads it
    const u32 still = add(2, 40.f);

    const Parts three_that_moved_and_two_that_did_not{
        {body, body_previous}, {body, body_previous}, {still, still}, {body, body_previous}, {still, still}};
    const std::vector<float> each_once{10.f, 11.f, 12.f, 20.f, 21.f, 22.f, 40.f, 41.f};
    CHECK(flush(three_that_moved_and_two_that_did_not) == each_once);
    CHECK(palettes.offset(body) == 0);
    CHECK(palettes.offset(body_previous) == 3 * bone_bytes);
    CHECK(palettes.offset(still) == 6 * bone_bytes);

    // The next flush of the frame has other memory: what it reads is written there again.
    const Parts late{{still, still}, {body, body}};
    const std::vector<float> written_again{40.f, 41.f, 10.f, 11.f, 12.f};
    CHECK(flush(late) == written_again);
    CHECK(palettes.offset(still) == 0);
    CHECK(palettes.offset(body) == 2 * bone_bytes);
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

namespace
{
xray::render::LeafGroup leaves_around(tests::Random& random, const Fvector& middle, u32 count)
{
    xray::render::LeafGroup group;
    for (u32 i = 0; i < count; ++i)
    {
        const Fvector at{middle.x + random(-20.f, 20.f), middle.y + random(-5.f, 5.f), middle.z + random(-20.f, 20.f)};
        const Fvector half{random(0.05f, 4.f), random(0.05f, 4.f), random(0.05f, 4.f)};
        group.hold(i, {at, half.magnitude()}, Fbox().setb(at, half));
        group.reach[i] = random.below(4) ? _sqr(random(10.f, 90.f)) : flt_max;
        group.bulk[i] = random.below(8) ? group.radius[i] : flt_max;
    }
    return group;
}
} // namespace

TEST(render, leaves_are_seen_as_one_by_one)
{
    using namespace xray::render;
    tests::Random random{0x1EAF};
    for (u32 round = 0; round < 400; ++round)
    {
        const u32 count = 1 + random.below(LeafGroup::Size);
        const LeafGroup group = leaves_around(random, {random(-40.f, 40.f), 0.f, random(-40.f, 40.f)}, count);

        Fplane planes[6];
        const u32 sides = 3 + random.below(4);
        for (u32 i = 0; i < sides; ++i)
        {
            planes[i].n = Fvector{random(-1.f, 1.f), random(-1.f, 1.f), random(-1.f, 1.f)}.normalize();
            planes[i].d = random(-60.f, 5.f);
        }
        CFrustum view;
        view.CreateFromPlanes(planes, sides);
        const u64 wanted = group.held & ~(u64(random.below(~0u)) << random.below(32));
        const u64 seen = group.seen_through(LeafOpening{view}, wanted);
        CHECK(!(seen & ~wanted), "round %u: only the wanted are answered", round);
        for (u32 i = 0; i < count; ++i)
        {
            if (!(wanted >> i & 1))
                continue;
            float outside = -flt_max; // by the plane it is furthest past
            for (u32 k = 0; k < sides; ++k)
            {
                const Fplane& plane = view.planes[k];
                const Fvector half{group.box_half[0][i], group.box_half[1][i], group.box_half[2][i]};
                const float size = _abs(plane.n.x) * half.x + _abs(plane.n.y) * half.y + _abs(plane.n.z) * half.z;
                outside = std::max(outside, plane.classify({group.x[i], group.y[i], group.z[i]}) - size);
            }
            if (_abs(outside) > 0.001f)
                CHECK((seen >> i & 1) == (outside < 0.f), "round %u, leaf %u of %u: %.4f outside", round, i, count, outside);
        }
    }
}

TEST(render, a_leaf_is_drawn_within_its_distance)
{
    using namespace xray::render;
    tests::Random random{0xD157};
    for (u32 round = 0; round < 400; ++round)
    {
        LeafGroup group = leaves_around(random, Fvector{}, LeafGroup::Size);
        group.drawn = u64(random.below(~0u)) << 32 | random.below(~0u);
        const LeafDistance distance{{random(-80.f, 80.f), 0.f, random(-80.f, 80.f)}, random(0.5f, 1.5f), random(0.0001f, 0.002f)};
        const u64 verdict = group.measure(distance);
        for (u32 i = 0; i < LeafGroup::Size; ++i)
        {
            const float band = group.drawn >> i & 1 ? _sqr(g_level_leaves->dead_band) : 1.f;
            const float away = distance.camera.distance_to_sqr({group.x[i], group.y[i], group.z[i]});
            const float worth = away * distance.zoom / band / group.reach[i];
            const float large = away * distance.least / band / group.bulk[i];
            if (_abs(worth - 1.f) > 0.001f && _abs(large - 1.f) > 0.001f)
                CHECK((verdict >> i & 1) == (worth < 1.f && large < 1.f), "round %u, leaf %u: %.4f of its reach, %.4f of its size",
                    round, i, worth, large);
        }
    }
}

TEST(render, a_leaf_passes_its_distance_over_time)
{
    using xray::render::LeafGroup;
    LeafGroup group;
    for (u32 i = 0; i < 3; ++i)
        group.hold(i, {{float(i), 0.f, 0.f}, 1.f}, Fbox().setb({float(i), 0.f, 0.f}, {0.5f, 0.5f, 0.5f}));
    const auto near_to = [](float a, float b) { return _abs(a - b) < 0.0001f; };

    group.take(0b001, 10.f, 1.f);
    CHECK(group.drawn == 0b001 && !group.fading, "the first verdict holds at once");
    group.take(0b011, 11.f, 1.f);
    CHECK(group.fading == 0b010 && near_to(group.cover[1], 0.f), "the second comes in from nothing");
    group.take(0b011, 11.25f, 1.f);
    CHECK(near_to(group.cover[1], 0.25f), "a quarter of the way: %.3f", group.cover[1]);
    group.take(0b001, 11.25f, 1.f);
    CHECK(group.drawn == 0b001 && near_to(group.cover[1], 0.25f), "turned back it goes from where it stands: %.3f", group.cover[1]);
    group.take(0b001, 11.4f, 1.f);
    CHECK(near_to(group.cover[1], 0.1f), "and out: %.3f", group.cover[1]);
    group.take(0b001, 11.6f, 1.f);
    CHECK(!group.fading, "until it is gone");
    group.take(0b111, 12.f, 0.f);
    CHECK(group.drawn == 0b111 && !group.fading, "without a span it is there at once");
}

TEST(render, a_draw_record_is_what_its_shader_reads)
{
    using namespace xray::render;
    // The rows da_draw_begin of shaders/r3/da_draw_record.h takes each value from.
    constexpr size_t kRow = sizeof(Fvector4);
    CHECK(offsetof(DrawRecord, place) == 0);
    CHECK(offsetof(DrawRecord, wv) == 4 * kRow);
    CHECK(offsetof(DrawRecord, w) == 7 * kRow);
    CHECK(offsetof(DrawRecord, wvp_nojit) == 10 * kRow);
    CHECK(offsetof(DrawRecord, wvp_prev) == 14 * kRow);
    CHECK(offsetof(DrawRecord, material) == 18 * kRow);
    CHECK(offsetof(DrawRecord, hemi_pos) == 19 * kRow);
    CHECK(offsetof(DrawRecord, hemi_neg) == 20 * kRow);

    Fmatrix world, view, project, world_view, whole;
    world.setXYZ(0.3f, -1.1f, 0.7f);
    world.c.set(12.f, -3.f, 40.f);
    view.build_camera_dir({1.f, 2.f, 3.f}, Fvector{0.6f, 0.f, 0.8f}, {0.f, 1.f, 0.f});
    project.build_projection(deg2rad(67.f), 0.5625f, 0.2f, 300.f);
    world_view.mul_43(view, world);
    whole.mul(project, world_view);
    DrawRecord record;
    write_record_rows(record.place.wvp, whole);
    write_record_rows(record.wv, world_view);

    Fvector4 point, wanted;
    point.set(0.5f, 1.5f, -2.f, 1.f);
    whole.transform(wanted, point);
    for (u32 i = 0; i < 4; ++i)
    {
        const Fvector4& row = record.place.wvp[i];
        const float value = row.x * point.x + row.y * point.y + row.z * point.z + row.w * point.w;
        const float right = (&wanted.x)[i];
        CHECK_NEAR(value, right, 1e-3f, "row %u of the clip position: %f, wanted %f", i, value, right);
    }
    world_view.transform(wanted, point);
    for (u32 i = 0; i < 3; ++i)
    {
        const Fvector4& row = record.wv[i];
        const float value = row.x * point.x + row.y * point.y + row.z * point.z + row.w * point.w;
        const float right = (&wanted.x)[i];
        CHECK_NEAR(value, right, 1e-3f, "row %u of the view position: %f, wanted %f", i, value, right);
    }
}

TEST(render, places_of_a_buffer_never_lie_over_each_other)
{
    constexpr u32 kSize = 4096;
    xray::render::RangeList free;
    free.give(0, kSize);
    xr_vector<bool> taken(kSize);
    struct Place
    {
        u32 at, count;
    };
    xr_vector<Place> places;
    u32 seed = 12345;
    const auto next = [&seed](u32 below) { return (seed = seed * 1664525u + 1013904223u) / 65536u % below; };
    const auto give = [&](u32 index) {
        const Place p = places[index];
        places[index] = places.back();
        places.pop_back();
        std::fill_n(taken.begin() + p.at, p.count, false);
        free.give(p.at, p.count);
    };
    for (u32 step = 0; step < 4000; ++step)
    {
        if (!places.empty() && next(5) < 2)
        {
            give(next(u32(places.size())));
            continue;
        }
        const u32 count = 1 + next(200);
        // The first run of free elements that is long enough, counted one by one.
        u32 wanted = xray::render::RangeList::none;
        for (u32 at = 0, run = 0; at < kSize; ++at)
            if ((run = taken[at] ? 0 : run + 1) == count)
            {
                wanted = at + 1 - count;
                break;
            }
        const u32 at = free.take(count);
        CHECK(at == wanted, "step %u: %u elements at %u, wanted at %u", step, count, at, wanted);
        if (at != wanted || at == xray::render::RangeList::none)
            continue;
        std::fill_n(taken.begin() + at, count, true);
        places.push_back({at, count});
    }
    while (!places.empty())
        give(next(u32(places.size())));
    CHECK(free.parts() == 1 && free.take(kSize) == 0, "what was given back whole is one part again");
}

TEST(render, squares_of_a_page_never_lie_over_each_other)
{
    constexpr u32 kSide = 256, kSmallest = 8, kPages = 3;
    using Pages = xray::render::SquarePages<kSide, kSmallest, kPages>;
    static Pages pages;
    Pages::Square square;
    CHECK(!pages.take(kSmallest, square), "no page is open");
    CHECK(Pages::side_for(3) == 8 && Pages::side_for(8) == 8 && Pages::side_for(97) == 128 && Pages::side_for(256) == 256);

    pages.open(0);
    pages.open(2);
    constexpr u32 kCells = kSide / kSmallest;
    std::vector<bool> taken(kPages * kCells * kCells);
    const auto mark = [&](const Pages::Square& s, bool in_use) {
        for (u32 y = s.y / kSmallest; y < u32(s.y + s.side) / kSmallest; ++y)
        {
            for (u32 x = s.x / kSmallest; x < u32(s.x + s.side) / kSmallest; ++x)
            {
                const size_t cell = (size_t(s.page) * kCells + y) * kCells + x;
                CHECK(taken[cell] != in_use, "page %u, %u,%u, side %u", s.page, s.x, s.y, s.side);
                taken[cell] = in_use;
            }
        }
    };
    // Whether a square of this side is free somewhere on a page, cell by cell.
    const auto room = [&](u32 page, u32 side) {
        const u32 cells = side / kSmallest;
        for (u32 y = 0; y < kCells; y += cells)
        {
            for (u32 x = 0; x < kCells; x += cells)
            {
                bool all = true;
                for (u32 i = 0; i < cells * cells && all; ++i)
                    all = !taken[(size_t(page) * kCells + y + i / cells) * kCells + x + i % cells];
                if (all)
                    return true;
            }
        }
        return false;
    };

    std::vector<Pages::Square> squares;
    u32 seed = 4321;
    const auto next = [&seed](u32 below) { return (seed = seed * 1664525u + 1013904223u) / 65536u % below; };
    for (u32 step = 0; step < 3000; ++step)
    {
        if (!squares.empty() && next(5) < 2)
        {
            const u32 index = next(u32(squares.size()));
            mark(squares[index], false);
            pages.give(squares[index]);
            squares[index] = squares.back();
            squares.pop_back();
            continue;
        }
        const u32 side = Pages::side_for(1 + next(next(4) ? 40 : kSide));
        const u32 wanted = room(0, side) ? 0 : room(2, side) ? 2 : kPages;
        const bool took = pages.take(side, square);
        CHECK(took == (wanted < kPages), "step %u: side %u", step, side);
        if (!took)
            continue;
        CHECK(square.page == wanted && square.side == side && square.x % side == 0 && square.y % side == 0,
            "step %u: page %u, %u,%u, side %u of %u", step, square.page, square.x, square.y, square.side, side);
        mark(square, true);
        squares.push_back(square);
    }
    CHECK(!pages.is_empty(0));
    for (const Pages::Square& s : squares)
        pages.give(s);
    CHECK(pages.is_empty(0) && pages.is_empty(2), "what was given back whole is a whole page again");

    CHECK(pages.take(kSide, square) && square.page == 0 && pages.take(kSide, square) && square.page == 2 && !pages.take(kSmallest, square));
    pages.close(2);
    pages.open(2);
    CHECK(pages.is_empty(2) && !pages.is_empty(0), "a page that was closed holds nothing");
    CHECK(!pages.take(2 * kSide, square), "no square is larger than a page");
}

TEST(render, ranges_of_device_memory_never_lie_over_each_other)
{
    using gvk::impl::MemoryRanges;
    constexpr u32 kBlocks = 4;
    constexpr u32 kGrains = 8192;
    constexpr u64 kBytes = kGrains * MemoryRanges::kGrain;
    MemoryRanges ranges;
    u32 first[kBlocks];
    for (u32 block = 0; block < kBlocks; ++block)
        first[block] = ranges.Add(block, kBytes);
    xr_vector<u8> taken(kBlocks * kGrains);
    struct Taken
    {
        MemoryRanges::Place place;
        u32 grains;
    };
    xr_vector<Taken> all;
    u32 closed = kBlocks;
    u32 seed = 54321;
    const auto next = [&seed](u32 below) { return (seed = seed * 1664525u + 1013904223u) / 65536u % below; };
    const auto give = [&](u32 index) {
        const Taken t = all[index];
        all[index] = all.back();
        all.pop_back();
        const auto block = taken.begin() + t.place.block * kGrains;
        std::fill_n(block + t.place.offset / MemoryRanges::kGrain, t.grains, u8(0));
        const bool whole = ranges.Give(t.place.range);
        CHECK(whole == (std::find(block, block + kGrains, u8(1)) == block + kGrains), "a block is whole when nothing of it is taken");
    };
    // Whether a block has room, counted grain by grain.
    const auto room = [&](u32 grains, u32 align) {
        for (u32 block = 0; block < kBlocks; ++block)
        {
            if (block == closed)
                continue;
            // `from`: the first aligned grain of the free run the loop is in.
            for (u32 at = 0, from = 0; at < kGrains; ++at)
            {
                if (taken[block * kGrains + at])
                    from = (at + align) / align * align;
                else if (at + 1 >= from + grains)
                    return true;
            }
        }
        return false;
    };
    for (u32 step = 0; step < 40000; ++step)
    {
        if (step % 5000 == 2500)
        {
            closed = next(kBlocks);
            ranges.Close(first[closed]);
        }
        else if (step % 5000 == 4000)
        {
            ranges.Open(first[closed]);
            closed = kBlocks;
        }
        if (!all.empty() && next(100) < 49)
        {
            give(next(u32(all.size())));
            continue;
        }
        const u64 bytes = 1 + u64(next(8) ? next(20000) : next(600000));
        const u64 alignment = 1ull << next(17);
        const u32 grains = u32(MemoryRanges::Rounded(bytes) / MemoryRanges::kGrain);
        Taken t{{}, grains};
        if (!ranges.Take(bytes, alignment, t.place))
        {
            CHECK(!room(grains, u32(std::max<u64>(alignment / MemoryRanges::kGrain, 1))), "step %u: there is room for %llu bytes", step, bytes);
            if (!all.empty())
                give(next(u32(all.size())));
            continue;
        }
        CHECK(t.place.block < kBlocks && t.place.block != closed && !(t.place.offset % alignment) &&
                t.place.offset + grains * MemoryRanges::kGrain <= kBytes,
            "step %u: block %u, offset %llu", step, t.place.block, t.place.offset);
        const auto at = taken.begin() + t.place.block * kGrains + t.place.offset / MemoryRanges::kGrain;
        CHECK(std::find(at, at + grains, u8(1)) == at + grains, "step %u: a range over another one", step);
        std::fill_n(at, grains, u8(1));
        all.push_back(t);
    }
    if (closed != kBlocks)
        ranges.Open(first[closed]);
    while (!all.empty())
        give(next(u32(all.size())));
    u32 whole = 0, parts = 0;
    ranges.EachFree([&](u32, u64 offset, u64 size) {
        ++parts;
        whole += !offset && size == kBytes;
    });
    CHECK(parts == kBlocks && whole == kBlocks, "%u parts, %u of them whole blocks", parts, whole);
    for (const u32 range : first)
        ranges.Remove(range);
    MemoryRanges::Place none;
    CHECK(!ranges.Take(1, 1, none), "nothing is left of blocks that went");
}

TEST(render, a_set_found_by_its_contents_names_the_living)
{
    // The driver gives the handle that went last to the next object, and every object has a serial of its own.
    constexpr u32 kObjects = 64, kItems = 3, kLayouts = 2;
    xr_vector<u64> handles; // free ones
    for (u64 handle = 4 * kObjects; handle; --handle)
        handles.push_back(handle);
    xr_map<u64, u32> serials; // of the objects behind the handles
    u32 serial = 0;
    struct Dead
    {
        u64 handle;
        u64 frame;
    };
    xr_deque<Dead> dead;
    xr_vector<u64> objects;
    const auto make = [&] {
        const u64 handle = handles.back();
        handles.pop_back();
        serials[handle] = ++serial;
        return handle;
    };
    for (u32 i = 0; i < kObjects; ++i)
        objects.push_back(make());

    struct Written
    {
        u32 serials[kItems];
        u32 layout;
        u64 bound;
    };
    xr_vector<Written> sets;
    gvk::impl::SetCache<u32, u32, u64> cache; // sets and layouts from 1
    u32 seed = 777;
    const auto next = [&seed](u32 below) { return (seed = seed * 1664525u + 1013904223u) / 65536u % below; };
    u32 found = 0;
    for (u64 frame = 1; frame <= 2000; ++frame)
    {
        while (!dead.empty() && dead.front().frame + gvk::impl::kHandleFrames <= frame)
        {
            handles.push_back(dead.front().handle);
            dead.pop_front();
        }
        if (dead.size() < 2 * kObjects)
        {
            u64& object = objects[next(kObjects)];
            dead.push_back({object, frame});
            object = make();
        }
        for (u32 draw = 0; draw < 40; ++draw)
        {
            // Mostly the same few bindings, as a level's draws are.
            const u32 base = next(4) ? next(8) : next(kObjects - kItems);
            const u64 items[kItems] = {objects[base], objects[base + 1], objects[base + 2]};
            const u32 layout = 1 + base % kLayouts;
            const u64 key = (items[0] * 31 + items[1]) * 31 + items[2] % 7 + layout; // it collides now and then
            bool write = false;
            u32 set = cache.Find(key, layout, items, kItems, frame, write);
            if (!set)
            {
                sets.push_back({{}, layout, 0});
                set = u32(sets.size());
                cache.Add(set, key, layout, items, kItems, frame);
                write = true;
            }
            Written& w = sets[set - 1];
            CHECK(w.layout == layout, "frame %llu: a set of another layout", frame);
            if (write)
            {
                CHECK(!w.bound || w.bound + gvk::impl::kSetIdleFrames < frame, "frame %llu: a set is written that frame %llu bound", frame, w.bound);
                for (u32 i = 0; i < kItems; ++i)
                    w.serials[i] = serials[items[i]];
            }
            else
                ++found;
            for (u32 i = 0; i < kItems; ++i)
                CHECK(w.serials[i] == serials[items[i]], "frame %llu: a set names a dead object", frame);
            w.bound = frame;
        }
    }
    CHECK(found > 2000 * 20, "%u of the draws found their set written", found);
    CHECK(sets.size() < 2000 && sets.size() == cache.Size(), "%u sets", u32(sets.size()));
}

namespace
{
// The frame's memory and the slots of a context, as ConstantCache sees them.
struct ConstantContext
{
    u64 frame = 1;
    bool full = false;
    u32 writes = 0;
    u32 binds = 0;
    xr_vector<u8> memory;
    gvk::Constants bound[xray::render::ConstantLayout::kStages][xray::render::ConstantLayout::kSlots];

    u64 Frame() const { return frame; }
    bool WriteConstants(const void* data, u32 bytes, gvk::Constants& constants)
    {
        constants = {};
        if (full)
            return false;
        ++writes;
        constants = {frame, u32(memory.size()), bytes};
        const u8* from = static_cast<const u8*>(data);
        memory.insert(memory.end(), from, from + bytes);
        return true;
    }
    void SetConstants(const gvk::ConstantBinding* bindings, u32 count)
    {
        binds += count;
        for (u32 i = 0; i < count; ++i)
            bound[u32(bindings[i].stage)][bindings[i].slot] = bindings[i].constants;
    }
    // What a shader of the stage reads there; -1 when it is zeros or the memory of a frame that ended.
    int read(gvk::Stage stage, u32 slot) const
    {
        const gvk::Constants& at = bound[u32(stage)][slot];
        int value = -1;
        if (at.buffer == frame)
            memcpy(&value, &memory[at.offset], sizeof(value));
        return value;
    }
    void next_frame()
    {
        ++frame;
        memory.clear();
    }
};
} // namespace

TEST(render, a_draw_reads_the_constants_set_last)
{
    using namespace xray::render;
    using gvk::Stage;
    ConstantValues shared(64), world(64), light(64);

    // `shared` is read by two stages, `world` by the vertex shader of both tables, `light` by one pixel shader.
    ConstantLayout first, second;
    ConstantValues* bound[ConstantLayout::kStages][ConstantLayout::kSlots]{};
    bound[u32(Stage::VS)][0] = bound[u32(Stage::PS)][2] = &shared;
    bound[u32(Stage::VS)][1] = &world;
    const xr_vector<ConstantValues*> of_first = first.build(bound);
    bound[u32(Stage::PS)][2] = &light;
    const xr_vector<ConstantValues*> of_second = second.build(bound);
    CHECK(of_first.size() == 2 && of_second.size() == 3, "%zu and %zu distinct buffers", of_first.size(), of_second.size());
    CHECK(first.index[u32(Stage::VS)][0] == first.index[u32(Stage::PS)][2], "one buffer in two slots");
    CHECK(first.index[u32(Stage::CS)][0] == ConstantLayout::kNone, "a slot nobody fills");

    ConstantContext context;
    ConstantCache cache;
    const auto use = [&cache](const ConstantLayout& layout, const xr_vector<ConstantValues*>& values) {
        cache.use(&layout, [&](u32 i) { return values[i]; });
    };
    const auto set = [&cache](Stage stage, u32 slot, int value) {
        cache.change(stage, slot, [&](ConstantValues& values) { values.update(0, &value, sizeof(value)); });
    };

    use(first, of_first);
    set(Stage::VS, 0, 10);
    set(Stage::VS, 1, 20);
    cache.flush(context);
    CHECK(context.read(Stage::VS, 0) == 10 && context.read(Stage::PS, 2) == 10 && context.read(Stage::VS, 1) == 20,
        "the first draw");
    CHECK(context.writes == 2 && context.binds == 3, "%u written, %u bound", context.writes, context.binds);

    set(Stage::PS, 2, 10);
    set(Stage::CS, 0, 99);
    cache.flush(context);
    CHECK(context.writes == 2 && context.binds == 3, "the same values: %u written, %u bound", context.writes, context.binds);

    use(second, of_second);
    set(Stage::PS, 2, 30);
    cache.flush(context);
    CHECK(context.read(Stage::PS, 2) == 30 && context.read(Stage::VS, 0) == 10 && context.writes == 3 && context.binds == 4,
        "another table binds what differs: %u written, %u bound", context.writes, context.binds);

    use(first, of_first);
    cache.flush(context);
    CHECK(context.read(Stage::PS, 2) == 10 && context.writes == 3 && context.binds == 5, "back to the first table");

    context.next_frame();
    cache.flush(context);
    CHECK(context.read(Stage::VS, 0) == 10 && context.read(Stage::PS, 2) == 10 && context.read(Stage::VS, 1) == 20,
        "a frame ended between two draws");

    // `light` was written in the frame that ended: its table finds it there again.
    use(second, of_second);
    cache.flush(context);
    CHECK(context.read(Stage::PS, 2) == 30, "a value of an older frame: %d", context.read(Stage::PS, 2));

    context.full = true;
    set(Stage::VS, 1, 21);
    cache.flush(context);
    CHECK(context.read(Stage::VS, 1) == -1, "no memory");
    context.full = false;
    cache.flush(context);
    CHECK(context.read(Stage::VS, 1) == 21, "memory again: %d", context.read(Stage::VS, 1));

    cache.forget();
    std::fill(std::begin(context.bound[u32(Stage::VS)]), std::end(context.bound[u32(Stage::VS)]), gvk::Constants{});
    set(Stage::VS, 1, 22);
    cache.flush(context);
    CHECK(context.read(Stage::VS, 1) == -1, "no table is in use");
    use(second, of_second);
    cache.flush(context);
    CHECK(context.read(Stage::VS, 0) == 10 && context.read(Stage::VS, 1) == 21, "the context was cleared by another hand");
}

TEST(render, a_setup_runs_once_in_its_epoch)
{
    using namespace xray::render;
    using gvk::Stage;
    constexpr ConstantRate kFrame = ConstantRate::Frame, kView = ConstantRate::View;

    // Two tables read `shared`: the first its member 3, the second that one and member 70.
    ConstantValues shared(2048, 100), empty(64), light(64, 2);
    CHECK(shared.member_words() == 2 && !empty.member_words() && light.member_words() == 1);
    ConstantLayout layout;
    ConstantValues* bound[ConstantLayout::kStages][ConstantLayout::kSlots]{};
    bound[u32(Stage::VS)][0] = bound[u32(Stage::PS)][0] = &shared;
    bound[u32(Stage::VS)][1] = &empty;
    bound[u32(Stage::PS)][1] = &light;
    const xr_vector<ConstantValues*> values = layout.build(bound);
    ConstantCache cache;
    cache.use(&layout, [&](u32 i) { return values[i]; });
    // Buffer after buffer in the order of the layout: `shared`, `empty` without a word, `light`.
    CHECK(values.size() == 3 && values[0] == &shared && values[1] == &empty && values[2] == &light);
    const u64 first[]{1u << 3, 0, 0}, second[]{1u << 3, 1u << (70 - 64), 1u << 1};

    CHECK(!cache.keeps_all(kFrame, 5, first), "nothing is filled");
    shared.keep(kFrame, 5, 3);
    CHECK(cache.keeps_all(kFrame, 5, first) && !cache.keeps_all(kView, 5, first), "each rate has marks of its own");
    CHECK(!cache.keeps_all(kFrame, 5, second) && shared.keeps(kFrame, 5, 3) && !shared.keeps(kFrame, 5, 70),
        "the other table finds what the first has filled");
    shared.keep(kFrame, 5, 70);
    light.keep(kFrame, 5, 1);
    CHECK(cache.keeps_all(kFrame, 5, second));

    shared.overwrite(3);
    CHECK(!cache.keeps_all(kFrame, 5, first) && shared.keeps(kFrame, 5, 70), "a value set by hand");
    shared.keep(kFrame, 5, 3);
    CHECK(!cache.keeps_all(kFrame, 6, first), "another epoch");
    shared.keep(kFrame, 6, 70);
    CHECK(!shared.keeps(kFrame, 6, 3) && shared.keeps(kFrame, 6, 70), "the marks of the epoch before are gone");

    ConstantEpoch::frame_end();
    ConstantEpoch::frame_changed();
    const u64 outside = ConstantEpoch::frame();
    CHECK(outside && ConstantEpoch::frame() != outside, "nothing is settled outside of a frame");
    ConstantEpoch::frame_begin();
    const u64 frame = ConstantEpoch::frame();
    CHECK(frame > outside && ConstantEpoch::frame() == frame && ConstantEpoch::next() != frame);
    ConstantEpoch::frame_changed();
    CHECK(ConstantEpoch::frame() > frame, "a change within the frame");
    ConstantEpoch::frame_end();
}

TEST(render, a_constant_is_found_by_its_name)
{
    using namespace xray::render;
    static_assert(ConstantName("m_WVP") == ConstantName::of("m_WVP"), "a literal and a text have one number");
    static_assert(ConstantName("m_WVP") != ConstantName("m_WV") && !ConstantName{});

    const auto no_clash = [](u32 kept, u32 other) { CHECK(false, "constants %u and %u have one number", kept, other); };
    for (const u32 count : {0u, 1u, 2u, 3u, 64u, 65u, 700u})
    {
        std::vector<ConstantName> table;
        for (u32 i = 0; i < count; ++i)
            table.push_back(ConstantName::of("da_constant_" + std::to_string(i)));
        const auto name = [&](u32 i) { return table[i]; };
        ConstantNames names;
        names.build(count, name, no_clash);
        for (u32 i = 0; i < count; ++i)
            CHECK(names.find(table[i], name) == i, "constant %u of %u", i, count);
        for (u32 i = count; i < count + 1000; ++i)
            CHECK(names.find(ConstantName::of("da_constant_" + std::to_string(i)), name) == ConstantNames::kNone,
                "%u constants answer for a name they lack", count);
    }

    // Of two constants of one name the first answers, and the table is told of the second.
    const ConstantName twice[]{"eye_position", "timers", "eye_position"};
    const auto name = [&](u32 i) { return twice[i]; };
    u32 told = 0;
    ConstantNames names;
    names.build(3, name, [&](u32 kept, u32 other) { told += kept == 0 && other == 2 ? 1 : 100; });
    CHECK(told == 1, "%u", told);
    CHECK(names.find("eye_position", name) == 0 && names.find("timers", name) == 1);
}

TEST(render, a_stage_reads_what_its_slot_was_given_last)
{
    using namespace xray::render;
    using gvk::Stage;
    constexpr u32 kStages = u32(Stage::Count), kSlots = 32;
    int objects[8]{}, foreign = 0;

    // The slots of a context, and what a shader has to find in them. A slot nobody has named yet holds what another hand
    // left there, and has to keep it.
    int* context[kStages][kSlots];
    int* wanted[kStages][kSlots];
    const auto cleared_by_another_hand = [&] {
        for (u32 stage = 0; stage < kStages; ++stage)
        {
            std::fill(std::begin(context[stage]), std::end(context[stage]), &foreign);
            std::fill(std::begin(wanted[stage]), std::end(wanted[stage]), &foreign);
        }
    };
    cleared_by_another_hand();

    SlotBindings<int, kSlots> slots;
    u32 calls = 0;
    const auto flush = [&] {
        calls = 0;
        slots.flush([&](Stage stage, u32 first, u32 count, int* const* run) {
            ++calls;
            std::copy_n(run, count, context[u32(stage)] + first);
        });
    };
    const auto set = [&](Stage stage, u32 slot, int* object) {
        slots.set(stage, slot, object);
        wanted[u32(stage)][slot] = object;
    };

    set(Stage::PS, 0, &objects[0]);
    set(Stage::PS, 31, &objects[1]);
    flush();
    CHECK(calls == 2, "the unknown slots between two are not said: %u calls", calls);
    for (u32 slot = 1; slot < 31; ++slot)
        set(Stage::PS, slot, &objects[2]);
    flush();
    CHECK(calls == 1, "a run is one call: %u", calls);
    set(Stage::PS, 3, &objects[3]);
    set(Stage::PS, 9, nullptr);
    flush();
    CHECK(calls == 1, "two changes among known slots: %u calls", calls);
    CHECK(slots.bound(Stage::PS) == ~(1u << 9) && !slots.bound(Stage::VS), "%08x bound", slots.bound(Stage::PS));
    set(Stage::PS, 3, &objects[3]);
    set(Stage::PS, 9, nullptr);
    flush();
    CHECK(!calls, "the same again: %u calls", calls);

    slots.forget();
    cleared_by_another_hand();
    CHECK(!slots.holds(Stage::PS, 3, &objects[3]) && !slots.holds(Stage::PS, 9, nullptr), "nothing is known");
    set(Stage::PS, 9, nullptr);
    flush();
    CHECK(calls == 1 && !context[u32(Stage::PS)][9], "null is said to a context nothing is known of");

    tests::Random random{0x51D7};
    for (u32 round = 0; round < 20000; ++round)
    {
        for (u32 change = random.below(6); change; --change)
        {
            const u32 pick = random.below(9);
            set(Stage(random.below(kStages)), random.below(kSlots), pick < 8 ? &objects[pick] : nullptr);
        }
        if (!random.below(500))
        {
            slots.forget();
            cleared_by_another_hand();
        }
        if (random.below(3))
            continue;
        flush();
        CHECK(!memcmp(context, wanted, sizeof(context)), "round %u", round);
    }
}

TEST(render, a_block_is_shared_by_the_shaders_that_agree_on_it)
{
    using namespace gvk::impl;
    for (u32 i = 0; i < kSharedBlockCount; ++i)
        CHECK(SharedBlock(kSharedBlocks[i]) == i, "block %u", i);
    CHECK(SharedBlock("$Globals") == kSharedBlockCount, "the buffer of a shader is its own");
    CHECK(SharedBlock("") == kSharedBlockCount, "a buffer without a name is of its shader");

    SharedLayouts layouts;
    CHECK(layouts.Take(0, 11), "the first shader says how the block lies");
    CHECK(layouts.Take(0, 11), "one that agrees shares it");
    CHECK(!layouts.Take(0, 13), "one that does not has a block of its own");
    CHECK(layouts.Take(1, 13), "the blocks are told apart");
}

TEST(render, offsets_given_with_the_sets_stay_within_the_device)
{
    using namespace gvk::impl;
    constexpr u32 stages = u32(gvk::Stage::CS);
    constexpr u32 slots = 14;
    for (u32 limit = 0; limit < 100; ++limit)
    {
        const DynamicShares shares = ShareDynamic(limit, slots);
        u32 sum = 0, most = 0;
        for (u32 s = 0; s < stages; ++s)
        {
            sum += shares[s];
            most = std::max<u32>(most, shares[s]);
        }
        const u32 room = limit > kSharedBlockCount ? limit - kSharedBlockCount : 0;
        CHECK(sum == std::min(room, stages * slots), "limit %u: %u of %u are given", limit, sum, room);
        CHECK(most <= slots, "limit %u: a stage has %u", limit, most);
        CHECK(shares[stages] == std::min(limit, slots), "limit %u: a dispatch has %u", limit, shares[stages]);
        CHECK(shares[u32(gvk::Stage::VS)] == most, "limit %u: no stage has more than the vertices", limit);
    }
}

TEST(render, a_shader_reads_the_constants_its_code_names)
{
    namespace gs = gvk::shader;
    // The ids of a module with two constant buffers, `10` of four members and `11` of two.
    constexpr u32 kFloat = 1, kZero = 2, kTwo = 3, kDynamic = 4, kFirst = 10, kSecond = 11, kBound = 32;
    constexpr u32 kDecorate = 71, kConstant = 43, kFunction = 54, kAccessChain = 65, kCopyObject = 83;
    struct Module
    {
        std::vector<u32> words{0x07230203, 0x00010600, 0, kBound, 0};
        void add(u32 op, std::initializer_list<u32> operands)
        {
            words.push_back(u32(operands.size() + 1) << 16 | op);
            words.insert(words.end(), operands);
        }
    };
    const auto read = [&](auto body) {
        Module module;
        gs::Reflection reflection;
        constexpr std::pair<u32, u32> buffers[] = {{kFirst, 4}, {kSecond, 2}};
        for (const auto& [variable, members] : buffers)
        {
            module.add(kDecorate, {variable, 33, 1000});
            gs::Resource& resource = reflection.resources.emplace_back();
            resource.count = 1;
            resource.bindingWord = u32(module.words.size() - 1);
            gs::ConstantBuffer& buffer = reflection.cbuffers.emplace_back();
            buffer.resource = u32(reflection.resources.size() - 1);
            buffer.members.resize(members);
        }
        module.add(kConstant, {kFloat, kZero, 0});
        module.add(kConstant, {kFloat, kTwo, 2});
        module.add(kFunction, {kFloat, 20, 0, 21});
        body(module);
        gs::MarkReadMembers(module.words.data(), module.words.size(), reflection);
        u32 bits = 0, bit = 0;
        for (const gs::ConstantBuffer& buffer : reflection.cbuffers)
        {
            for (const gs::Member& member : buffer.members)
                bits |= u32(member.read) << bit++;
        }
        return bits;
    };

    CHECK(read([](Module&) {}) == 0, "nothing is read");
    CHECK(read([](Module& m) { m.add(kAccessChain, {kFloat, 22, kFirst, kTwo}); }) == 0b000100, "one member");
    CHECK(read([](Module& m) {
        m.add(kAccessChain, {kFloat, 22, kFirst, kZero, kDynamic});
        m.add(kAccessChain, {kFloat, 23, kSecond, kZero});
    }) == 0b010001, "an element of an array, and a member of the other buffer");
    CHECK(read([](Module& m) { m.add(kAccessChain, {kFloat, 22, kFirst, kDynamic}); }) == 0b001111,
        "a member nobody can tell");
    CHECK(read([](Module& m) { m.add(kAccessChain, {kFloat, 22, kSecond, kTwo}); }) == 0b110000, "a member that is not there");
    CHECK(read([](Module& m) { m.add(kCopyObject, {kFloat, 22, kSecond}); }) == 0b110000, "the buffer goes elsewhere");
    CHECK(read([](Module& m) { m.words.push_back(9u << 16 | kAccessChain); }) == 0b111111, "a module that breaks off");
}

TEST(render, two_descriptions_of_a_state_share_no_words)
{
    // Every field at the top of its range and next to it: no field reaches into another's bits.
    std::vector<gvk::RasterizerDesc> raster(1, gvk::RasterizerDesc{gvk::FILL_SOLID, gvk::CULL_BACK});
    const auto raster_with = [&](auto change) { raster.push_back(raster[0]); change(raster.back()); };
    raster_with([](auto& d) { d.FillMode = gvk::FILL_WIREFRAME; });
    raster_with([](auto& d) { d.CullMode = gvk::CULL_NONE; });
    raster_with([](auto& d) { d.CullMode = gvk::CULL_FRONT; });
    raster_with([](auto& d) { d.FrontCounterClockwise = TRUE; });
    raster_with([](auto& d) { d.DepthClipEnable = TRUE; });
    raster_with([](auto& d) { d.ScissorEnable = TRUE; });
    raster_with([](auto& d) { d.MultisampleEnable = TRUE; });
    raster_with([](auto& d) { d.AntialiasedLineEnable = TRUE; });
    raster_with([](auto& d) { d.DepthBias = -1; });
    raster_with([](auto& d) { d.DepthBiasClamp = 1.f; });
    raster_with([](auto& d) { d.SlopeScaledDepthBias = 1.f; });

    std::vector<gvk::DepthStencilDesc> depth(1);
    const auto depth_with = [&](auto change) { depth.push_back(depth[0]); change(depth.back()); };
    depth_with([](auto& d) { d.DepthEnable = TRUE; });
    depth_with([](auto& d) { d.StencilEnable = TRUE; });
    depth_with([](auto& d) { d.DepthWriteMask = gvk::DEPTH_WRITE_MASK_ALL; });
    depth_with([](auto& d) { d.DepthFunc = gvk::COMPARISON_ALWAYS; });
    depth_with([](auto& d) { d.DepthFunc = gvk::COMPARISON_NEVER; });
    depth_with([](auto& d) { d.StencilReadMask = 0xff; });
    depth_with([](auto& d) { d.StencilReadMask = 1; });
    depth_with([](auto& d) { d.StencilWriteMask = 0xff; });
    depth_with([](auto& d) { d.StencilWriteMask = 1; });
    for (gvk::DepthStencilOpDesc gvk::DepthStencilDesc::*face :
        {&gvk::DepthStencilDesc::FrontFace, &gvk::DepthStencilDesc::BackFace})
    {
        for (const gvk::StencilOp op : {gvk::STENCIL_OP_KEEP, gvk::STENCIL_OP_DECR})
        {
            depth_with([&](auto& d) { (d.*face).StencilFailOp = op; });
            depth_with([&](auto& d) { (d.*face).StencilDepthFailOp = op; });
            depth_with([&](auto& d) { (d.*face).StencilPassOp = op; });
        }
        depth_with([&](auto& d) { (d.*face).StencilFunc = gvk::COMPARISON_ALWAYS; });
        depth_with([&](auto& d) { (d.*face).StencilFunc = gvk::COMPARISON_NEVER; });
    }

    std::vector<gvk::BlendDesc> blend(1);
    const auto blend_with = [&](auto change) { blend.push_back(blend[0]); change(blend.back()); };
    blend_with([](auto& d) { d.AlphaToCoverageEnable = TRUE; });
    blend_with([](auto& d) { d.IndependentBlendEnable = TRUE; });
    for (u32 i = 0; i < 8; ++i)
    {
        blend_with([i](auto& d) { d.RenderTarget[i].BlendEnable = TRUE; });
        for (const gvk::Blend factor : {gvk::BLEND_ZERO, gvk::BLEND_INV_SRC1_ALPHA})
        {
            blend_with([&](auto& d) { d.RenderTarget[i].SrcBlend = factor; });
            blend_with([&](auto& d) { d.RenderTarget[i].DestBlend = factor; });
            blend_with([&](auto& d) { d.RenderTarget[i].SrcBlendAlpha = factor; });
            blend_with([&](auto& d) { d.RenderTarget[i].DestBlendAlpha = factor; });
        }
        for (const gvk::BlendOp op : {gvk::BLEND_OP_ADD, gvk::BLEND_OP_MAX})
        {
            blend_with([&](auto& d) { d.RenderTarget[i].BlendOp = op; });
            blend_with([&](auto& d) { d.RenderTarget[i].BlendOpAlpha = op; });
        }
        blend_with([i](auto& d) { d.RenderTarget[i].RenderTargetWriteMask = 1; });
        blend_with([i](auto& d) { d.RenderTarget[i].RenderTargetWriteMask = gvk::COLOR_WRITE_ENABLE_ALL; });
    }

    const auto check = [](const auto& all, pcstr kind) {
        for (size_t i = 0; i < all.size(); ++i)
        {
            for (size_t j = 0; j < all.size(); ++j)
                CHECK((gvk::WordsOf(all[i]) == gvk::WordsOf(all[j])) == (i == j), "%s: %zu and %zu", kind, i, j);
        }
    };
    check(raster, "rasterizer");
    check(depth, "depth and stencil");
    check(blend, "blend");
}

namespace
{
struct RasterObject
{
    gvk::RasterizerDesc made_of;
    void GetDesc(gvk::RasterizerDesc* desc) const { *desc = made_of; }
};

// A device that keeps what it made and gives one object for one description.
struct RasterDevice
{
    static inline std::vector<std::unique_ptr<RasterObject>> objects;
    static inline u32 asked;

    static void defaults(gvk::RasterizerDesc& desc) { desc = {gvk::FILL_SOLID, gvk::CULL_BACK}; }
    static RasterObject* make(const gvk::RasterizerDesc& desc)
    {
        ++asked;
        for (const auto& object : objects)
        {
            if (gvk::WordsOf(object->made_of) == gvk::WordsOf(desc))
                return object.get();
        }
        return objects.emplace_back(std::make_unique<RasterObject>(RasterObject{desc})).get();
    }
};
} // namespace

TEST(render, a_state_changed_over_a_pass_lasts_until_the_next_pass)
{
    using namespace xray::render;
    RasterDevice::objects.clear();
    RasterDevice::asked = 0;

    RasterObject* const one_sided = RasterDevice::make({gvk::FILL_SOLID, gvk::CULL_BACK});
    RasterObject* const two_sided = RasterDevice::make({gvk::FILL_SOLID, gvk::CULL_NONE});

    EditedState<RasterObject, gvk::RasterizerDesc, RasterDevice> state;
    RasterObject* bound = nullptr;
    CHECK(state.take(bound) && !bound, "nothing is set, and the context is told so");
    CHECK(!state.take(bound), "it knows");

    state.set(one_sided);
    CHECK(state.take(bound) && bound == one_sided, "the pass's own");
    state.set(one_sided);
    CHECK(!state.take(bound), "the same pass");

    state.put(state.desc().CullMode, gvk::CULL_NONE);
    CHECK(state.take(bound) && bound == two_sided, "a change that makes another pass's state is that state");
    CHECK(state.own_desc().CullMode == gvk::CULL_BACK, "the pass is what it was");

    state.set(one_sided);
    CHECK(state.take(bound) && bound == one_sided, "the pass set again drops the change");

    state.put(state.desc().ScissorEnable, TRUE);
    state.set(one_sided);
    CHECK(!state.take(bound), "a change no draw saw");
    CHECK(!state.desc().ScissorEnable, "leaves nothing behind");

    state.put(state.desc().CullMode, gvk::CULL_NONE);
    state.put(state.desc().CullMode, gvk::CULL_BACK);
    CHECK(!state.take(bound) && bound == one_sided, "a change taken back");

    const u32 asked = RasterDevice::asked;
    for (u32 i = 0; i < 100; ++i)
    {
        state.set(i % 2 ? one_sided : two_sided);
        state.put(state.desc().DepthBias, 100);
        CHECK(state.take(bound) && bound->made_of.DepthBias == 100, "draw %u", i);
        CHECK(bound->made_of.CullMode == (i % 2 ? gvk::CULL_BACK : gvk::CULL_NONE), "draw %u", i);
    }
    CHECK(RasterDevice::asked == asked + 2, "asked %u times for two states", RasterDevice::asked - asked);

    state.touch();
    CHECK(state.take(bound), "something bound with it is another");

    state.forget();
    CHECK(state.take(bound) && !bound, "the context was cleared by another hand");
    CHECK(state.desc().CullMode == gvk::CULL_BACK && !state.desc().DepthBias, "from the defaults on");
}

TEST(render, a_lamps_place_on_the_screen_holds_all_it_lights)
{
    using namespace xray::render;
    tests::Random random{0x1A3B};
    constexpr u32 width = 1920, height = 1080;
    constexpr float grow = 0.25f;
    u32 placed = 0;
    for (u32 round = 0; round < 4000; ++round)
    {
        const Fvector eye{ random(-50.f, 50.f), random(-10.f, 10.f), random(-50.f, 50.f) };
        const Fvector ahead = Fvector{ random(-1.f, 1.f), random(-.6f, .6f), random(-1.f, 1.f) }.normalize();
        Fmatrix view, project;
        view.build_camera_dir(eye, ahead, { 0.f, 1.f, 0.f });
        project.build_projection(deg2rad(random(20.f, 90.f)), float(height) / float(width), 0.2f, 500.f);

        const float range = random(0.5f, 20.f);
        const Fvector position = Fvector{ random(-20.f, 20.f), random(-15.f, 15.f), random(-20.f, 20.f) }
            .mad(eye, 1.f).mad(ahead, random(0.f, 60.f));
        LampVolume volume;
        volume.ball = { position, range };
        volume.pyramid = !!random.below(3);
        Fvector depth{}, side{}, up{};
        if (volume.pyramid)
        {
            depth = Fvector{ random(-1.f, 1.f), random(-1.f, 1.f), random(-1.f, 1.f) }.normalize();
            side.crossproduct(depth, Fvector{ .3f, .5f, .1f }).normalize();
            up.crossproduct(side, depth);
            const float half = range * tanf(deg2rad(random(10.f, 90.f)) / 2.f);
            depth.mul(range);
            side.mul(half);
            up.mul(half);
            volume.corners[0] = position;
            for (u32 i = 0; i < 4; ++i)
                volume.corners[i + 1].add(position, depth).mad(side, i & 1 ? 1.f : -1.f).mad(up, i & 2 ? 1.f : -1.f);
        }
        LampOutline outline;
        if (!lamp_outline(volume, view, project, width, height, grow, outline))
            continue;
        ++placed;
        CHECK(outline.x0 <= outline.x1 && outline.x1 < width && outline.y0 <= outline.y1 && outline.y1 < height,
            "round %u: %u..%u, %u..%u", round, outline.x0, outline.x1, outline.y0, outline.y1);
        for (u32 k = 0; k < 64; ++k)
        {
            // A point the lamp lights, and as far off it as the volume is grown.
            Fvector point = Fvector{ random(-1.f, 1.f), random(-1.f, 1.f), random(-1.f, 1.f) }.normalize();
            if (volume.pyramid)
            {
                const float deep = random(0.f, 1.f);
                point.mul(depth, deep).mad(side, deep * random(-1.f, 1.f)).mad(up, deep * random(-1.f, 1.f));
                if (point.magnitude() > range)
                    continue;
            }
            else
                point.mul(random(0.f, range));
            point.add(position);
            point.mad(Fvector{ random(-1.f, 1.f), random(-1.f, 1.f), random(-1.f, 1.f) }.normalize(), random(0.f, grow));
            Fvector seen;
            view.transform_tiny(seen, point);
            CHECK(seen.z >= outline.nearest - 0.001f, "round %u: %.3f before %.3f", round, seen.z, outline.nearest);
            const float x = (.5f + .5f * seen.x / seen.z * project.i.x) * float(width);
            const float y = (.5f - .5f * seen.y / seen.z * project.j.y) * float(height);
            CHECK(x >= float(outline.x0) && x <= float(outline.x1 + 1) && y >= float(outline.y0) && y <= float(outline.y1 + 1),
                "round %u: %.1f %.1f outside %u..%u, %u..%u", round, x, y, outline.x0, outline.x1, outline.y0, outline.y1);
        }
    }
    CHECK(placed > 400, "%u lamps lay on the screen whole", placed);
}

TEST(render, a_lamp_goes_out_of_sight_by_three_answers)
{
    using namespace xray::render;
    const Fvector eye{ 1.f, 2.f, 3.f };
    const Fsphere ball{ { 10.f, 0.f, 0.f }, 4.f };
    LampSight sight;
    CHECK(!sight.hidden(eye, ball, 100), "nothing was asked");
    for (u32 frame = 100; frame < 103; ++frame)
    {
        CHECK(!sight.hidden(eye, ball, frame + 1), "frame %u", frame);
        sight.answer(false, eye, ball, frame);
    }
    CHECK(sight.hidden(eye, ball, 104), "three misses in a row");
    CHECK(!sight.hidden(eye, ball, 102 + g_lamp_sight->holds + 1), "an old answer says nothing");
    CHECK(!sight.hidden({ 1.f, 2.2f, 3.f }, ball, 104), "the eye has moved");
    CHECK(!sight.hidden(eye, { { 10.2f, 0.f, 0.f }, 4.f }, 104), "the lamp has moved");
    CHECK(!sight.hidden(eye, { { 10.f, 0.f, 0.f }, 4.2f }, 104), "the lamp has grown");

    sight.answer(true, eye, ball, 103);
    CHECK(!sight.hidden(eye, ball, 104), "one sight of it is enough");
    sight.answer(false, eye, ball, 104);
    CHECK(!sight.hidden(eye, ball, 105), "the count begins anew");

    sight.answer(false, eye, ball, 105);
    sight.answer(false, eye, ball, 106);
    CHECK(sight.hidden(eye, ball, 107), "three misses in a row");
    sight.answer(false, eye, ball, 106 + g_lamp_sight->holds + 1);
    CHECK(!sight.hidden(eye, ball, 106 + g_lamp_sight->holds + 2), "a lamp that was off the screen begins anew");
}

namespace frame_memory_tests
{
using namespace xray::render;

constexpr u64 page = 64 * 1024;
constexpr u64 largest_heap = 256ull << 20;

u64 bytes_of(const FrameShape& shape)
{
    u64 texel = 8;
    switch (shape.format)
    {
    case gvk::FMT_L8: texel = 1; break;
    case gvk::FMT_R16F: texel = 2; break;
    case gvk::FMT_A8R8G8B8:
    case gvk::FMT_G16R16F:
    case gvk::FMT_R32F: texel = 4; break;
    default: break;
    }
    return (shape.width * shape.height * texel + page - 1) / page * page;
}
} // namespace frame_memory_tests

TEST(render, targets_needed_together_share_no_memory)
{
    using namespace frame_memory_tests;
    constexpr u32 whole_frame = (1u << u32(FramePass::Count)) - 1;
    const FrameSetup sizes[]{ { 0, 1707, 960, 2560, 1440 }, { 0, 3840, 2160, 3840, 2160 }, { 0, 64, 64, 64, 64 } };
    for (FrameSetup setup : sizes)
    {
        for (setup.options = 0; setup.options < FrameRtGi * 2; ++setup.options)
        {
            FrameNeeds needs[frame_target_count]{};
            u32 lives[frame_target_count]{};
            u64 apart = 0, together = 0, single = 0;
            for (u32 i = 0; i < frame_target_count; ++i)
            {
                const FrameTarget target{ u8(i) };
                FrameShape shape;
                const bool there = frame_target_shape(target, setup, shape);
                lives[i] = frame_target_life(target, setup.options);
                CHECK(there == (lives[i] != 0), "%s, options %x", frame_target_name(target), setup.options);
                CHECK(lives[i] != whole_frame, "%s, options %x: read before it is made", frame_target_name(target), setup.options);
                if (!there)
                    continue;
                CHECK(shape.width && shape.height && shape.format != gvk::FMT_UNKNOWN, "%s", frame_target_name(target));
                needs[i] = { bytes_of(shape), page, 3 };
                apart += needs[i].size;
                single = std::max(single, needs[i].size);
            }

            const FramePlan plan = plan_frame_memory(setup.options, needs);
            for (const FramePlan::Heap& heap : plan.heaps)
            {
                together += heap.size;
                CHECK(heap.size <= std::max(largest_heap, single), "options %x: a heap of %llu", setup.options, heap.size);
            }
            CHECK(together * 2 < apart, "options %x, %ux%u: %llu of %llu", setup.options, setup.width, setup.height, together, apart);
            for (u32 i = 0; i < frame_target_count; ++i)
            {
                const FramePlace& a = plan.places[i];
                CHECK((a.heap == FramePlace::own) == !needs[i].size, "%s", frame_target_name(FrameTarget(i)));
                if (a.heap == FramePlace::own)
                    continue;
                CHECK(a.offset % page == 0 && a.offset + needs[i].size <= plan.heaps[a.heap].size, "%s", frame_target_name(FrameTarget(i)));
                for (u32 k = 0; k < i; ++k)
                {
                    const FramePlace& b = plan.places[k];
                    if (a.heap != b.heap || !(lives[i] & lives[k]))
                        continue;
                    CHECK(a.offset + needs[i].size <= b.offset || b.offset + needs[k].size <= a.offset, "options %x: %s and %s",
                        setup.options, frame_target_name(FrameTarget(i)), frame_target_name(FrameTarget(k)));
                }
            }
        }
    }
}

TEST(render, the_scene_lies_in_either_of_its_targets_once_they_exchange)
{
    using namespace xray::render;
    for (const u32 options : { u32(FrameAdvanced), u32(FrameAdvanced | FrameUpscale) })
    {
        const u32 scene = frame_target_life(FrameTarget::Generic0, options);
        const u32 other = frame_target_life(FrameTarget::Generic, options);
        const FramePass last = options & FrameUpscale ? FramePass::Upscale : FramePass::Display;
        for (u32 pass = u32(FramePass::Combine); pass <= u32(last); ++pass)
        {
            CHECK(scene >> pass & 1u, "options %x: the scene is gone in %s", options, frame_pass_name(FramePass(pass)));
            CHECK((other >> pass & 1u) == (pass >= u32(FramePass::AntiAliasing)), "options %x: the other in %s", options,
                frame_pass_name(FramePass(pass)));
        }
    }
}

TEST(render, a_target_lies_where_the_device_lets_it)
{
    using namespace frame_memory_tests;
    FrameNeeds needs[frame_target_count]{};
    needs[u32(FrameTarget::Color)] = { 10 * page, page, 1 };
    needs[u32(FrameTarget::SmaaEdges)] = { 6 * page, page, 2 };
    needs[u32(FrameTarget::SmaaBlend)] = { 3 * page + 1, page, 6 };
    needs[u32(FrameTarget::SunShaftsMask)] = { page, 4 * page, 4 };
    needs[u32(FrameTarget::Generic0)] = { 8 * page, page, 7, true };
    const FramePlan plan = plan_frame_memory(0, needs);
    const auto place = [&](FrameTarget target) { return plan.places[u32(target)]; };
    CHECK(plan.heaps.size() == 3, "%zu heaps", plan.heaps.size());
    CHECK(place(FrameTarget::Color).heap != place(FrameTarget::SmaaEdges).heap, "no memory suits both");
    CHECK(place(FrameTarget::SmaaBlend).heap == place(FrameTarget::SmaaEdges).heap, "both are needed at once, one memory suits them");
    CHECK(place(FrameTarget::SmaaBlend).offset == 6 * page, "%llu", place(FrameTarget::SmaaBlend).offset);
    CHECK(plan.heaps[place(FrameTarget::SmaaEdges).heap].memory_types == 2, "the memory both can lie in");
    CHECK(place(FrameTarget::SunShaftsMask).heap != place(FrameTarget::SmaaBlend).heap, "the heap is of the other's memory now");
    CHECK(place(FrameTarget::Generic0).heap == FramePlace::own, "it asks for memory of its own");
    CHECK(place(FrameTarget::Bloom0).heap == FramePlace::own, "nothing is known of it");
}

namespace
{
// The corners of every triangle by the vertices' former numbers, from the smallest on, so that its side is kept.
std::vector<std::array<u32, 3>> triangles_of(std::span<const u16> indices, const xr_vector<u32>* former)
{
    std::vector<std::array<u32, 3>> triangles(indices.size() / 3);
    for (size_t i = 0; i < triangles.size(); ++i)
    {
        std::array<u32, 3>& t = triangles[i];
        for (size_t k = 0; k < 3; ++k)
            t[k] = former ? (*former)[indices[i * 3 + k]] : indices[i * 3 + k];
        std::rotate(t.begin(), std::min_element(t.begin(), t.end()), t.end());
    }
    std::sort(triangles.begin(), triangles.end());
    return triangles;
}
} // namespace

TEST(render, a_mesh_is_drawn_vertex_by_vertex)
{
    using namespace xray::render;
    constexpr u32 side = 24, cache = 24;
    tests::Random random;
    std::vector<std::array<u16, 3>> grid;
    const auto at = [](u32 x, u32 y) { return u16(y * (side + 1) + x); };
    for (u32 y = 0; y < side; ++y)
    {
        for (u32 x = 0; x < side; ++x)
        {
            grid.push_back({at(x, y), at(x + 1, y), at(x, y + 1)});
            grid.push_back({at(x + 1, y), at(x + 1, y + 1), at(x, y + 1)});
        }
    }
    for (size_t i = grid.size(); i > 1; --i)
        std::swap(grid[i - 1], grid[random.below(unsigned(i))]);
    grid.push_back({7, 7, 9}); // a triangle without an area
    xr_vector<u16> before;
    for (const auto& t : grid)
        before.insert(before.end(), t.begin(), t.end());

    constexpr u32 vertices = (side + 1) * (side + 1) + 3; // the last three have no triangle
    xr_vector<u16> after = before;
    const xr_vector<u32> former = vertex_cache_order(after, vertices, cache);
    CHECK(triangles_of(before, nullptr) == triangles_of(after, &former), "the same triangles, each with its side");

    std::vector<u32> numbers(former.begin(), former.end());
    std::sort(numbers.begin(), numbers.end());
    CHECK(numbers.size() == vertices);
    for (u32 i = 0; i < numbers.size(); ++i)
        CHECK(numbers[i] == i, "vertex %u is numbered once", i);
    u32 next = 0;
    for (const u16 index : after)
    {
        CHECK(index <= next, "the vertices are numbered as they are drawn");
        next += index == next;
    }

    const u32 triangles = u32(before.size() / 3);
    const u32 misses = vertex_cache_misses(after, cache);
    CHECK(misses < triangles * 3 / 4, "%u vertices shaded for %u triangles", misses, triangles);
    CHECK(vertex_cache_misses(before, cache) > triangles * 2, "the shuffled mesh is a bad one");
}

TEST(render, a_cache_of_vertices_forgets_the_oldest)
{
    using namespace xray::render;
    const std::vector<u16> indices{0, 1, 2, 0, 1, 3, 0, 1, 2};
    CHECK(vertex_cache_misses(indices, 4) == 4);
    CHECK(vertex_cache_misses(indices, 3) == 7, "%u", vertex_cache_misses(indices, 3));
    CHECK(vertex_cache_misses({}, 24) == 0);
    xr_vector<u16> nothing;
    CHECK(vertex_cache_order(nothing, 2, 24) == xr_vector<u32>({0, 1}));
}
