// Copyright (c) 2026 Grizzly
// Released under the MIT licence, see License.txt
//
// Sixty-four leaves of a sector's static geometry side by side: what a view's opening lets see of them and which are near
// enough to be drawn, four at a time, a bit per leaf.
#pragma once

#include "xrCDB/Frustum.h"
#include "xrCore/_fbox.h"
#include "xrCore/_sphere.h"

#include <bit>

namespace xray::render
{
// The planes of a view's opening into a sector, each spread over four leaves.
struct LeafOpening
{
    struct Side
    {
        __m128 normal[3], size[3], distance; // size: of the normal's components
    };
    Side sides[FRUSTUM_MAXPLANES];
    Fplane planes[FRUSTUM_MAXPLANES];
    u32 count;

    explicit LeafOpening(const CFrustum& view) : count(u32(view.p_count))
    {
        for (u32 i = 0; i < count; ++i)
        {
            const Fplane& plane = planes[i] = view.planes[i];
            for (u32 axis = 0; axis < 3; ++axis)
            {
                sides[i].normal[axis] = _mm_set1_ps(plane.n[axis]);
                sides[i].size[axis] = _mm_set1_ps(_abs(plane.n[axis]));
            }
            sides[i].distance = _mm_set1_ps(plane.d);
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

struct alignas(16) LeafGroup
{
    static constexpr u32 Size = 64;
    // A leaf that is drawn goes this much further out before it is dropped. Without the dead band, weapon sway and head bob
    // alone push the leaves standing at their distance back and forth across it, which reads as flicker.
    static constexpr float Sticky = 1.15f;

    Fvector centre{}, half{}; // the box of them all
    u64 held{}; // the places that hold a leaf
    u64 drawn{}; // within its draw distance this frame
    u64 fading{}; // on its way in or out across it
    u64 fresh{}; // not measured yet: takes its first verdict with no passage

    alignas(16) float x[Size]{}, y[Size]{}, z[Size]{}, radius[Size]{};
    float reach[Size]{}; // squared; how far its bulk is worth drawing
    float bulk[Size]{}; // the radius its size on the screen is judged by
    float box_centre[3][Size]{}, box_half[3][Size]{};
    float cover[Size]{}; // of a fading one: the share of its pixels that is drawn
    float since[Size]{}; // of a fading one: when its passage began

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
        const LeafOpening::Side* crossed[FRUSTUM_MAXPLANES];
        u32 crossings = 0;
        for (u32 i = 0; i < opening.count; ++i)
        {
            const Fplane& plane = opening.planes[i];
            const float middle = plane.classify(centre);
            const float size = _abs(plane.n.x) * half.x + _abs(plane.n.y) * half.y + _abs(plane.n.z) * half.z;
            if (middle - size > 0.f)
                return 0;
            if (middle + size > 0.f)
                crossed[crossings++] = &opening.sides[i];
        }
        if (!crossings)
            return wanted;

        u64 seen = 0;
        for (u32 first = 0; first < Size; first += 4)
        {
            if (!(wanted >> first & 15))
                continue;
            __m128 outside = _mm_setzero_ps();
            for (u32 i = 0; i < crossings; ++i)
            {
                const LeafOpening::Side& side = *crossed[i];
                const __m128 sphere = _mm_add_ps(
                    dot(side.normal, _mm_load_ps(x + first), _mm_load_ps(y + first), _mm_load_ps(z + first)), side.distance);
                outside = _mm_or_ps(outside, _mm_cmpgt_ps(sphere, _mm_load_ps(radius + first)));
                const __m128 middle = _mm_add_ps(dot(side.normal, _mm_load_ps(box_centre[0] + first),
                    _mm_load_ps(box_centre[1] + first), _mm_load_ps(box_centre[2] + first)), side.distance);
                const __m128 size = dot(side.size, _mm_load_ps(box_half[0] + first), _mm_load_ps(box_half[1] + first),
                    _mm_load_ps(box_half[2] + first));
                outside = _mm_or_ps(outside, _mm_cmpgt_ps(middle, size));
            }
            seen |= u64(~_mm_movemask_ps(outside) & 15) << first;
        }
        return seen & wanted;
    }

    // Those within their draw distance: as near as their bulk is worth, and large enough on the screen.
    u64 measure(const LeafDistance& distance) const
    {
        const __m128i lanes = _mm_set_epi32(8, 4, 2, 1);
        const __m128 one = _mm_set1_ps(1.f), sticky = _mm_set1_ps(Sticky * Sticky);
        const __m128 zoom = _mm_set1_ps(distance.zoom), least = _mm_set1_ps(distance.least);
        u64 verdict = 0;
        for (u32 first = 0; first < Size; first += 4)
        {
            const __m128 dx = _mm_sub_ps(_mm_load_ps(x + first), _mm_set1_ps(distance.camera.x));
            const __m128 dy = _mm_sub_ps(_mm_load_ps(y + first), _mm_set1_ps(distance.camera.y));
            const __m128 dz = _mm_sub_ps(_mm_load_ps(z + first), _mm_set1_ps(distance.camera.z));
            const __m128 away = _mm_add_ps(_mm_add_ps(_mm_add_ps(_mm_mul_ps(dx, dx), _mm_mul_ps(dy, dy)),
                _mm_mul_ps(dz, dz)), _mm_set1_ps(EPS));
            const __m128 before = _mm_castsi128_ps(
                _mm_cmpeq_epi32(_mm_and_si128(_mm_set1_epi32(int(drawn >> first & 15)), lanes), lanes));
            const __m128 band = _mm_or_ps(_mm_and_ps(before, sticky), _mm_andnot_ps(before, one));
            const __m128 worth = _mm_cmple_ps(_mm_mul_ps(away, zoom), _mm_mul_ps(_mm_load_ps(reach + first), band));
            const __m128 large = _mm_cmplt_ps(_mm_mul_ps(away, least), _mm_mul_ps(_mm_load_ps(bulk + first), band));
            verdict |= u64(_mm_movemask_ps(_mm_and_ps(worth, large))) << first;
        }
        return verdict & held;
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

private:
    static __m128 dot(const __m128 (&a)[3], __m128 bx, __m128 by, __m128 bz)
    {
        return _mm_add_ps(_mm_add_ps(_mm_mul_ps(a[0], bx), _mm_mul_ps(a[1], by)), _mm_mul_ps(a[2], bz));
    }
};
} // namespace xray::render
