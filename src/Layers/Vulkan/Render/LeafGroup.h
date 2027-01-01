// Copyright (c) 2026 Grizzly
// Released under the MIT licence, see License.txt
//
// Sixty-four leaves of a sector's static geometry side by side: what a view's opening lets see of them and which are near
// enough to be drawn, a bit per leaf.
#pragma once

#include "LeafLanes.h"

#include "xrCDB/Frustum.h"
#include "xrCore/_fbox.h"
#include "xrCore/_sphere.h"
#include "xrCore/Tuning.h"

#include <bit>

namespace xray::render
{
// The planes of a view's opening into a sector: one by one, and the numbers of all of them side by side. A place without
// a plane holds zeros, which leave nothing outside.
struct LeafOpening
{
    static_assert(FRUSTUM_MAXPLANES % 4 == 0);

    LeafSide sides[FRUSTUM_MAXPLANES];
    alignas(16) float normals[3][FRUSTUM_MAXPLANES]{}, sizes[3][FRUSTUM_MAXPLANES]{}, distances[FRUSTUM_MAXPLANES]{};
    u32 count;

    explicit LeafOpening(const CFrustum& view) : count(u32(view.p_count))
    {
        for (u32 i = 0; i < count; ++i)
        {
            const Fplane& plane = view.planes[i];
            distances[i] = sides[i].distance = plane.d;
            for (u32 axis = 0; axis < 3; ++axis)
            {
                normals[axis][i] = sides[i].normal[axis] = plane.n[axis];
                sizes[axis][i] = sides[i].size[axis] = _abs(plane.n[axis]);
            }
        }
    }
};

// What the draw distance of a frame is measured by.
struct LeafDistance
{
    Fvector camera;
    float zoom; // the squared share of the field of view the reaches are meant for
    float least; // the radius over the squared distance a leaf has to pass
};

struct LevelLeaves
{
    // Without it weapon sway and head bob alone push the leaves standing at their distance back and forth across it.
    float dead_band;

    void Read(const Tuning::Section& in) { in(dead_band, "dead_band", 1.f); }
};
inline const Tuning::Table<LevelLeaves> g_level_leaves{"engine_level_leaves"};

struct LeafGroup : LeafLanes
{
    Fvector centre{}, half{}; // the box of them all
    u64 held{}; // the places that hold a leaf
    u64 drawn{}; // within its draw distance this frame
    u64 fading{}; // on its way in or out across it
    u64 fresh{}; // not measured yet: takes its first verdict with no passage

    float cover[Size]{}; // of a fading one: the share of its pixels that is drawn
    float since[Size]{}; // of a fading one: when its passage began

    LeafGroup() : LeafLanes{} {}

    void hold(u32 i, const Fsphere& sphere, const Fbox& box)
    {
        const Fbox all = held ? Fbox{Fvector().sub(centre, half), Fvector().add(centre, half)}.merge(box) : box;
        all.get_CD(centre, half);
        x[i] = sphere.P.x;
        y[i] = sphere.P.y;
        z[i] = sphere.P.z;
        radius[i] = sphere.R;
        Fvector middle, size;
        box.get_CD(middle, size);
        for (u32 axis = 0; axis < 3; ++axis)
        {
            box_centre[axis][i] = middle[axis];
            box_half[axis][i] = size[axis];
        }
        held |= u64(1) << i;
        fresh |= u64(1) << i;
    }

    Fbox box(u32 i) const
    {
        const Fvector middle{box_centre[0][i], box_centre[1][i], box_centre[2][i]};
        const Fvector size{box_half[0][i], box_half[1][i], box_half[2][i]};
        return {Fvector().sub(middle, size), Fvector().add(middle, size)};
    }
    Fbox box() const { return {Fvector().sub(centre, half), Fvector().add(centre, half)}; }

    // Those of the wanted that the opening lets see, by their spheres and boxes.
    u64 seen_through(const LeafOpening& opening, u64 wanted) const
    {
        const auto dot = [](const float (&by)[3][FRUSTUM_MAXPLANES], u32 first, const Fvector& to) {
            return _mm_add_ps(_mm_add_ps(_mm_mul_ps(_mm_load_ps(by[0] + first), _mm_set1_ps(to.x)),
                _mm_mul_ps(_mm_load_ps(by[1] + first), _mm_set1_ps(to.y))), _mm_mul_ps(_mm_load_ps(by[2] + first),
                _mm_set1_ps(to.z)));
        };
        u32 outside = 0, crossing = 0;
        for (u32 first = 0; first < opening.count; first += 4)
        {
            const __m128 middle = _mm_add_ps(dot(opening.normals, first, centre), _mm_load_ps(opening.distances + first));
            const __m128 size = dot(opening.sizes, first, half);
            outside |= u32(_mm_movemask_ps(_mm_cmpgt_ps(_mm_sub_ps(middle, size), _mm_setzero_ps())));
            crossing |= u32(_mm_movemask_ps(_mm_cmpgt_ps(_mm_add_ps(middle, size), _mm_setzero_ps()))) << first;
        }
        if (outside)
            return 0;
        if (!crossing)
            return wanted;

        const LeafSide* crossed[FRUSTUM_MAXPLANES];
        u32 count = 0;
        for (; crossing; crossing &= crossing - 1)
            crossed[count++] = opening.sides + std::countr_zero(crossing);
        return simd::leaves->seen(*this, crossed, count, wanted);
    }

    // Those within their draw distance: as near as their bulk is worth, and large enough on the screen.
    u64 measure(const LeafDistance& distance) const
    {
        const Fvector& from = distance.camera;
        const LeafMeasure by{{from.x, from.y, from.z}, EPS, distance.zoom, distance.least, _sqr(g_level_leaves->dead_band)};
        return simd::leaves->measure(*this, by, drawn) & held;
    }

    // Takes the verdicts of a frame. A leaf that crossed its distance passes over `span` seconds, from where its last
    // passage stands; without a span it is there or gone at once.
    void take(u64 verdict, float now, float span)
    {
        u64 crossed = (verdict ^ drawn) & ~fresh;
        drawn = verdict;
        fresh = 0;
        if (span <= 0.f)
        {
            fading = 0;
            return;
        }
        for (; crossed; crossed &= crossed - 1)
        {
            const u32 i = u32(std::countr_zero(crossed));
            const u64 bit = u64(1) << i;
            const bool in = drawn & bit;
            const float shown = fading & bit ? cover[i] : in ? 0.f : 1.f;
            since[i] = now - (in ? shown : 1.f - shown) * span;
            fading |= bit;
        }
        for (u64 left = fading; left; left &= left - 1)
        {
            const u32 i = u32(std::countr_zero(left));
            const u64 bit = u64(1) << i;
            const float passed = clampr((now - since[i]) / span, 0.f, 1.f);
            cover[i] = drawn & bit ? passed : 1.f - passed;
            if (passed >= 1.f)
                fading &= ~bit;
        }
    }
};
} // namespace xray::render
