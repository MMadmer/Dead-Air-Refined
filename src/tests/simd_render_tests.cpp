// Copyright (c) 2026 Grizzly
// Released under the MIT licence, see License.txt
//
// What the renderer counts several numbers at once is what the plain code beside it here answers, at every level of
// instructions the processor has: leaves and spheres against a view, portals, a picture's transparency, the frames of a
// skinned vertex, triangles seen from above, half floats and the constants of a draw.
#include "xrCore/xrCore.h"
#include "xrCore/Cpu.h"
#include "xrCDB/Frustum.h"
#include "xrEngine/env/TopRaster.h"
#include "Layers/Vulkan/Backend/ConstantCache.h"
#include "Layers/Vulkan/Core/descriptor_sets.h"
#include "Layers/Vulkan/Core/gvk_simd.h"
#include "Layers/Vulkan/Render/LeafGroup.h"
#include "Layers/Vulkan/Render/PictureRows.h"
#include "Layers/Vulkan/Render/SectorVolume.h"
#include "Layers/Vulkan/Render/SkinVertex.h"

#include "check.h"

#include <algorithm>
#include <memory>
#include <random>
#include <set>
#include <vector>

using namespace xray::render;

namespace
{
// The levels this processor has.
std::vector<simd::Level> levels()
{
    std::vector<simd::Level> have{ simd::Level::Base };
    if (CPU::Has().avx2)
        have.push_back(simd::Level::Avx2);
    if (CPU::Has().avx512)
        have.push_back(simd::Level::Avx512);
    return have;
}

struct Dice
{
    std::mt19937 generator;

    explicit Dice(u32 seed) : generator(seed) {}
    u32 bits() { return generator(); }
    float number(float from, float to) { return std::uniform_real_distribution<float>(from, to)(generator); }
    Fvector place(float reach) { return { number(-reach, reach), number(-reach, reach), number(-reach, reach) }; }
};

// Planes in any direction, as many as an opening may have.
CFrustum any_view(Dice& dice, u32 count)
{
    Fplane planes[FRUSTUM_MAXPLANES];
    for (u32 i = 0; i < count; ++i)
    {
        planes[i].n = dice.place(1.f);
        planes[i].n.normalize_safe();
        planes[i].d = dice.number(-60.f, 10.f);
    }
    CFrustum view;
    view._clear();
    view.CreateFromPlanes(planes, count);
    return view;
}

float distance_to(const Fplane& plane, const Fvector& p) { return plane.n.x * p.x + plane.n.y * p.y + plane.n.z * p.z + plane.d; }

bool sphere_is_seen(const CFrustum& view, const Fsphere& sphere)
{
    for (u32 i = 0; i < view.p_count; ++i)
    {
        if (distance_to(view.planes[i], sphere.P) > sphere.R)
            return false;
    }
    return true;
}

// A square of texels, the first of them at the corner of the world.
struct Texels
{
    int nx, nz;
    float fx(float x) const { return x; }
    float fz(float z) const { return z; }
    size_t at(int x, int z) const { return size_t(z) * nx + x; }
};
} // namespace

TEST(simd_render, leaves_are_seen_as_one_by_one)
{
    Dice dice(1);
    const auto group = std::make_unique<LeafGroup>();
    for (u32 round = 0; round < 400; ++round)
    {
        for (u32 i = 0; i < LeafGroup::Size; ++i)
        {
            group->x[i] = dice.number(-90.f, 90.f);
            group->y[i] = dice.number(-90.f, 90.f);
            group->z[i] = dice.number(-90.f, 90.f);
            group->radius[i] = i % 9 ? dice.number(0.f, 20.f) : 0.f;
            for (u32 axis = 0; axis < 3; ++axis)
            {
                group->box_centre[axis][i] = dice.number(-90.f, 90.f);
                group->box_half[axis][i] = i % 7 ? dice.number(0.f, 15.f) : 0.f;
            }
        }
        const u32 count = dice.bits() % (FRUSTUM_MAXPLANES + 1);
        const CFrustum view = any_view(dice, count);
        const LeafOpening opening(view);
        const LeafSide* sides[FRUSTUM_MAXPLANES];
        for (u32 i = 0; i < count; ++i)
            sides[i] = opening.sides + i;

        const u64 asked = round % 3 ? u64(dice.bits()) << 32 | dice.bits() : ~u64(0);
        u64 wanted = 0;
        for (u32 i = 0; i < LeafGroup::Size; ++i)
        {
            bool seen = asked >> i & 1;
            for (u32 n = 0; n < count && seen; ++n)
            {
                const Fplane& plane = view.planes[n];
                const Fvector middle{ group->box_centre[0][i], group->box_centre[1][i], group->box_centre[2][i] };
                const float half = _abs(plane.n.x) * group->box_half[0][i] + _abs(plane.n.y) * group->box_half[1][i] +
                    _abs(plane.n.z) * group->box_half[2][i];
                seen = distance_to(plane, { group->x[i], group->y[i], group->z[i] }) <= group->radius[i] && distance_to(plane, middle) <= half;
            }
            wanted |= u64(seen) << i;
        }
        for (const simd::Level level : levels())
            CHECK(simd::leaves.at(level).seen(*group, sides, count, asked) == wanted, "%s, round %u", simd::name(level), round);
    }
}

TEST(simd_render, leaves_are_measured_as_one_by_one)
{
    Dice dice(2);
    const auto group = std::make_unique<LeafGroup>();
    for (u32 round = 0; round < 400; ++round)
    {
        for (u32 i = 0; i < LeafGroup::Size; ++i)
        {
            group->x[i] = dice.number(-90.f, 90.f);
            group->y[i] = dice.number(-90.f, 90.f);
            group->z[i] = dice.number(-90.f, 90.f);
            group->reach[i] = i % 11 ? dice.number(0.f, 9000.f) : flt_max;
            group->bulk[i] = i % 13 ? dice.number(0.f, 20.f) : 0.f;
        }
        const Fvector camera = dice.place(60.f);
        const LeafMeasure by{ { camera.x, camera.y, camera.z }, EPS, dice.number(0.2f, 2.f), dice.number(0.0001f, 0.01f),
            g_level_leaves->dead_band * g_level_leaves->dead_band };
        const u64 drawn = u64(dice.bits()) << 32 | dice.bits();
        u64 wanted = 0;
        for (u32 i = 0; i < LeafGroup::Size; ++i)
        {
            const float dx = group->x[i] - camera.x, dy = group->y[i] - camera.y, dz = group->z[i] - camera.z;
            const float away = dx * dx + dy * dy + dz * dz + by.nothing;
            const float band = drawn >> i & 1 ? by.band : 1.f;
            wanted |= u64(away * by.zoom <= group->reach[i] * band && away * by.least < group->bulk[i] * band) << i;
        }
        for (const simd::Level level : levels())
            CHECK(simd::leaves.at(level).measure(*group, by, drawn) == wanted, "%s, round %u", simd::name(level), round);
    }
}

TEST(simd_render, spheres_are_culled_as_one_by_one)
{
    Dice dice(3);
    for (u32 round = 0; round < 2000; ++round)
    {
        const CFrustum view = any_view(dice, dice.bits() % (FRUSTUM_MAXPLANES + 1));
        CullSpheres spheres;
        u32 wanted = 0;
        for (u32 i = 0; i < CullSpheres::COUNT; ++i)
        {
            const Fsphere sphere{ dice.place(90.f), i % 5 ? dice.number(0.f, 20.f) : 0.f };
            for (u32 axis = 0; axis < 3; ++axis)
                spheres.centre[axis][i] = sphere.P[axis];
            spheres.radius[i] = sphere.R;
            const bool seen = sphere_is_seen(view, sphere);
            wanted |= u32(seen) << i;
            u32 mask = view.getMask();
            CHECK((view.testSphere(sphere.P, sphere.R, mask) != fcvNone) == seen);
        }
        for (const simd::Level level : levels())
            CHECK(simd::cull.at(level).spheres(&view.planes[0].n.x, u32(view.p_count), spheres) == wanted, "%s, round %u", simd::name(level), round);
    }
}

TEST(simd_render, portals_are_found_as_one_by_one)
{
    Dice dice(4);
    for (u32 round = 0; round < 1000; ++round)
    {
        PortalBounds bounds;
        std::vector<Fsphere> portals(dice.bits() % 11);
        for (Fsphere& portal : portals)
        {
            portal = { dice.place(60.f), dice.number(0.5f, 8.f) };
            bounds.add(portal);
        }
        const Fsphere thing{ dice.place(60.f), dice.number(0.f, 30.f) };
        const CFrustum view = any_view(dice, 1 + dice.bits() % FRUSTUM_MAXPLANES);
        std::vector<u32> touched, seen, wanted_touched, wanted_seen;
        for (u32 i = 0; i < portals.size(); ++i)
        {
            const float dx = thing.P.x - portals[i].P.x, dy = thing.P.y - portals[i].P.y, dz = thing.P.z - portals[i].P.z;
            const float both = thing.R + portals[i].R;
            if (dx * dx + dy * dy + dz * dz <= both * both)
                wanted_touched.push_back(i);
            if (sphere_is_seen(view, portals[i]))
                wanted_seen.push_back(i);
        }
        bounds.touched(thing, [&](u32 i) { touched.push_back(i); });
        bounds.seen(view, [&](u32 i) { seen.push_back(i); });
        CHECK(touched == wanted_touched, "round %u", round);
        CHECK(seen == wanted_seen, "round %u", round);
    }
}

TEST(simd_render, a_picture_is_parted_as_pixel_by_pixel)
{
    Dice dice(5);
    constexpr u32 COUNT = 1031;
    std::vector<u32> black(COUNT), white(COUNT), wanted(COUNT), parted(COUNT);
    for (u32 round = 0; round < 60; ++round)
    {
        for (u32 i = 0; i < COUNT; ++i)
        {
            // What is drawn, over black and over white; and every fourth time two pixels that have nothing in common.
            const u32 alpha = round % 3 ? dice.bits() % 256 : (i / 40 % 2) * 255;
            black[i] = white[i] = 0;
            for (u32 shift = 0; shift < 24; shift += 8)
            {
                const u32 colour = (dice.bits() % 256) * alpha / 255;
                black[i] |= colour << shift;
                white[i] |= std::min(colour + 255 - alpha, 255u) << shift;
            }
            if (round % 4 == 3)
            {
                black[i] = dice.bits();
                white[i] = dice.bits();
            }
            const auto channel = [](u32 pixel, u32 shift) { return int(pixel >> shift & 255); };
            int gap = 0;
            for (u32 shift = 0; shift < 24; shift += 8)
                gap += channel(white[i], shift) - channel(black[i], shift);
            const int share = std::clamp(255 - (gap + 1) / 3, 0, 255);
            wanted[i] = u32(share) << 24;
            for (u32 shift = 0; shift < 24 && share; shift += 8)
                wanted[i] |= u32(std::min((channel(black[i], shift) * 255 + share / 2) / share, 255)) << shift;
        }
        for (const simd::Level level : levels())
        {
            const u32 count = round % 2 ? COUNT : COUNT - round;
            std::fill(parted.begin(), parted.end(), 0xdeadbeef);
            simd::pictures.at(level).part(black.data(), white.data(), parted.data(), count);
            CHECK(std::equal(parted.begin(), parted.begin() + count, wanted.begin()), "%s, round %u", simd::name(level), round);
            CHECK(std::all_of(parted.begin() + count, parted.end(), [](u32 pixel) { return pixel == 0xdeadbeef; }), "%s wrote past the end", simd::name(level));
        }
    }
}

TEST(simd_render, a_skinned_frame_is_packed_as_axis_by_axis)
{
    Dice dice(6);
    for (u32 round = 0; round < 20000; ++round)
    {
        const float reach = round % 3 == 0 ? 1.f : round % 3 == 1 ? 1.001f : 4.f;
        const Fvector frame[3]{ dice.place(reach), dice.place(reach), round % 5 ? dice.place(reach) : Fvector{ 0.f, -0.f, reach } };
        float largest = 1.f;
        for (const Fvector& d : frame)
            largest = std::max({ largest, std::fabs(d.x), std::fabs(d.y), std::fabs(d.z) });
        const auto axis = [&](float v) { return u32(std::clamp(v / largest * 0.5f + 0.5f, 0.f, 1.f) * 1023.f + 0.5f); };
        u32 packed[3];
        skin_pack_frame(frame, packed);
        for (u32 i = 0; i < 3; ++i)
            CHECK(packed[i] == (axis(frame[i].z) | axis(frame[i].y) << 10 | axis(frame[i].x) << 20), "round %u", round);
    }
}

TEST(simd_render, triangles_from_above_fill_the_texels_they_hold)
{
    Dice dice(7);
    const Texels texels{ 48, 40 };
    for (u32 round = 0; round < 3000; ++round)
    {
        const float size = round % 3 == 0 ? 1.f : round % 3 == 1 ? 4.f : 20.f;
        const Fvector middle{ dice.number(-4.f, 52.f), dice.number(-3.f, 3.f), dice.number(-4.f, 44.f) };
        Fvector corner[3];
        for (Fvector& c : corner)
        {
            c.add(middle, dice.place(size));
            // Corners on the centres and on the borders of texels.
            if (round % 7 == 0)
                c.set(float(iFloor(c.x)), c.y, float(iFloor(c.z)) + (round % 2 ? 0.5f : 0.f));
        }
        const auto &a = corner[0], &b = corner[1], &c = corner[2];

        std::vector<float> wanted(size_t(texels.nx) * texels.nz, flt_max), centres = wanted;
        std::vector<u8> wanted_cover(wanted.size()), cover = wanted_cover;
        const float area = (b.x - a.x) * (c.z - a.z) - (c.x - a.x) * (b.z - a.z);
        const float low = std::min({ a.y, b.y, c.y }), high = std::max({ a.y, b.y, c.y });
        for (int z = 0; z < texels.nz; ++z)
        {
            for (int x = 0; x < texels.nx; ++x)
            {
                const float px = float(x), pz = float(z);
                const float wa = (c.x - b.x) * (pz - b.z) - (px - b.x) * (c.z - b.z);
                const float wb = (a.x - c.x) * (pz - c.z) - (px - c.x) * (a.z - c.z);
                const float wc = (b.x - a.x) * (pz - a.z) - (px - a.x) * (b.z - a.z);
                const bool boxed = px >= std::min({ a.x, b.x, c.x }) && px <= std::max({ a.x, b.x, c.x }) &&
                    pz >= std::min({ a.z, b.z, c.z }) && pz <= std::max({ a.z, b.z, c.z });
                if (_abs(area) >= 1e-6f && boxed && wa * area >= 0.f && wb * area >= 0.f && wc * area >= 0.f)
                    wanted[texels.at(x, z)] = clampr((wa * a.y + wb * b.y + wc * c.y) * (1.f / area), low, high);

                bool touches = x >= iFloor(std::min({ a.x, b.x, c.x }) + 0.5f) && x <= iFloor(std::max({ a.x, b.x, c.x }) + 0.5f) &&
                    z >= iFloor(std::min({ a.z, b.z, c.z }) + 0.5f) && z <= iFloor(std::max({ a.z, b.z, c.z }) + 0.5f);
                for (u32 e = 0; e < 3 && touches; ++e)
                {
                    const Fvector &from = corner[e], &to = corner[(e + 1) % 3];
                    const float nx = from.z - to.z, nz = to.x - from.x;
                    float nearest = flt_max, furthest = -flt_max;
                    for (const Fvector& p : corner)
                    {
                        nearest = std::min(nearest, nx * p.x + nz * p.z);
                        furthest = std::max(furthest, nx * p.x + nz * p.z);
                    }
                    const float at = nx * px + nz * pz, half = 0.5f * (_abs(nx) + _abs(nz));
                    touches = at + half >= nearest && at - half <= furthest;
                }
                wanted_cover[texels.at(x, z)] = touches;
            }
        }
        env::raster_centres(texels, a, b, c, [&](size_t at, float y) { centres[at] = y; });
        env::raster_cover(texels, a, b, c, [&](size_t at) { cover[at] = 1; });
        CHECK(centres == wanted, "round %u", round);
        CHECK(cover == wanted_cover, "round %u", round);
    }
}

TEST(simd_render, four_halves_are_what_one_by_one_are)
{
    using namespace gvk::simd;
    // Every exponent, the ends of every rounding and what lies between, with both signs.
    for (u32 top = 0; top < 1u << 16; top += 4)
    {
        for (const u32 low : { 0u, 1u, 0x0fffu, 0x1000u, 0x1001u, 0x8000u, 0xffffu })
        {
            float values[4];
            for (u32 i = 0; i < 4; ++i)
                values[i] = std::bit_cast<float>((top + i) << 16 | low);
            const __m128i halves = FloatsToHalves(_mm_loadu_ps(values));
            u16 packed[8];
            _mm_storeu_si128(reinterpret_cast<__m128i*>(packed), _mm_packs_epi32(halves, halves));
            for (u32 i = 0; i < 4; ++i)
                CHECK(packed[i] == FloatToHalf(values[i]), "%08x", std::bit_cast<u32>(values[i]));
        }
    }
}

TEST(simd_render, a_key_of_contents_tells_them_apart)
{
    Dice dice(8);
    u64 contents[40];
    for (u64& word : contents)
        word = u64(dice.bits()) << 32 | dice.bits();
    std::set<u64> met;
    size_t asked = 0;
    for (u32 words = 0; words <= std::size(contents); ++words)
    {
        const size_t bytes = words * sizeof(u64);
        const u64 key = gvk::impl::ContentsKey(contents, bytes, 7);
        CHECK(key == gvk::impl::ContentsKey(contents, bytes, 7));
        met.insert(key);
        met.insert(gvk::impl::ContentsKey(contents, bytes, 8));
        asked += 2;
        for (u32 bit = 0; bit < words * 64; bit += 5, ++asked)
        {
            contents[bit / 64] ^= u64(1) << bit % 64;
            met.insert(gvk::impl::ContentsKey(contents, bytes, 7));
            contents[bit / 64] ^= u64(1) << bit % 64;
        }
    }
    CHECK(met.size() == asked, "%zu keys of %zu contents", met.size(), asked);
}

TEST(simd_render, rows_of_constants_are_sent_when_one_differs)
{
    struct Memory
    {
        u8 bytes[128];
        bool WriteConstants(const void* data, u32 size, gvk::Constants&)
        {
            memcpy(bytes, data, size);
            return true;
        }
    } memory;

    ConstantValues values(sizeof(memory.bytes), 70);
    alignas(16) float rows[4][4];
    for (u32 i = 0; i < 16; ++i)
        rows[i / 4][i % 4] = float(i);
    __m128 loaded[4];
    const auto load = [&] {
        for (u32 row = 0; row < 4; ++row)
            loaded[row] = _mm_load_ps(rows[row]);
    };
    load();
    values.update_rows(32, loaded, 4);
    CHECK(values.dirty());
    CHECK(values.write(memory, 1));
    CHECK(!memcmp(memory.bytes + 32, rows, sizeof(rows)));
    values.update_rows(32, loaded, 4);
    CHECK(!values.dirty());
    for (u32 i = 0; i < 16; ++i)
    {
        rows[i / 4][i % 4] += 0.5f;
        load();
        values.update_rows(32, loaded, 4);
        CHECK(values.dirty(), "number %u", i);
        CHECK(values.write(memory, 1));
        CHECK(!memcmp(memory.bytes + 32, rows, sizeof(rows)));
    }

    // What a setup gave a member lasts until its epoch ends or something else is written there.
    const u64 members[2]{ u64(1) << 3 | u64(1) << 63, u64(1) << 5 };
    for (const u32 member : { 3u, 63u, 69u })
        values.keep(ConstantRate::Frame, 10, member);
    CHECK(values.keeps_all(ConstantRate::Frame, 10, members));
    CHECK(!values.keeps_all(ConstantRate::Frame, 11, members));
    CHECK(!values.keeps_all(ConstantRate::View, 10, members));
    values.overwrite(69);
    CHECK(!values.keeps(ConstantRate::Frame, 10, 69));
    CHECK(values.keeps(ConstantRate::Frame, 10, 63));
    CHECK(!values.keeps_all(ConstantRate::Frame, 10, members));
}
