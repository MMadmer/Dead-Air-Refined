// Frustum.h: interface for the CFrustum class.
//
//////////////////////////////////////////////////////////////////////
#pragma once

#include <emmintrin.h>
#include <utility>

#include "Cull.h"
#include "xrCDB.h"

#include "xrCore/FixedVector.h"
#include "xrCore/_fbox.h"
#include "xrCore/_plane.h"

inline void set_box(CullBoxes& boxes, u32 index, const Fbox& box)
{
    for (u32 axis = 0; axis < 3; ++axis)
    {
        boxes.low[axis][index] = box.vMin[axis];
        boxes.high[axis][index] = box.vMax[axis];
    }
}

#pragma pack(push, 4)

enum EFC_Visible : u32
{
    fcvNone = 0,
    fcvPartial,
    fcvFully,
};

#define FRUSTUM_MAXPLANES 12
#define FRUSTUM_P_LEFT (1 << 0)
#define FRUSTUM_P_RIGHT (1 << 1)
#define FRUSTUM_P_TOP (1 << 2)
#define FRUSTUM_P_BOTTOM (1 << 3)
#define FRUSTUM_P_NEAR (1 << 4)
#define FRUSTUM_P_FAR (1 << 5)

#define FRUSTUM_P_LRTB (FRUSTUM_P_LEFT | FRUSTUM_P_RIGHT | FRUSTUM_P_TOP | FRUSTUM_P_BOTTOM)
#define FRUSTUM_P_ALL (FRUSTUM_P_LRTB | FRUSTUM_P_NEAR | FRUSTUM_P_FAR)

#define FRUSTUM_SAFE (FRUSTUM_MAXPLANES * 4)
using sPoly = svector<Fvector, FRUSTUM_SAFE>;

class CFrustum
{
    // The planes again, four side by side: what the tests below read.
    struct PlaneGroup
    {
        float x[4]{}, y[4]{}, z[4]{}, d[4]{};

        // In the order Fplane::classify adds, so both give the same number.
        ICF __m128 classify(__m128 px, __m128 py, __m128 pz) const
        {
            __m128 sum = _mm_add_ps(_mm_mul_ps(_mm_loadu_ps(x), px), _mm_mul_ps(_mm_loadu_ps(y), py));
            sum = _mm_add_ps(sum, _mm_mul_ps(_mm_loadu_ps(z), pz));
            return _mm_add_ps(sum, _mm_loadu_ps(d));
        }
    };

    // A sphere against four planes, a bit per plane.
    struct SphereLanes
    {
        u32 outside, clear; // behind the plane; not touching it

        ICF SphereLanes(const PlaneGroup& group, const Fvector& c, __m128 r)
        {
            const __m128 distance = group.classify(_mm_set1_ps(c.x), _mm_set1_ps(c.y), _mm_set1_ps(c.z));
            outside = _mm_movemask_ps(_mm_cmpgt_ps(distance, r));
            clear = _mm_movemask_ps(_mm_cmpge_ps(_mm_andnot_ps(_mm_set1_ps(-0.f), distance), r));
        }
    };

    // A box (min, max) against four planes by its two corners along each normal.
    struct BoxLanes
    {
        u32 outside, inside;

        ICF BoxLanes(const PlaneGroup& group, const float* box)
        {
            __m128 near_corner[3], far_corner[3];
            const float* const normals[]{ group.x, group.y, group.z };
            for (u32 axis = 0; axis < 3; ++axis)
            {
                const __m128 low = _mm_set1_ps(box[axis]), high = _mm_set1_ps(box[axis + 3]);
                const __m128i negative = _mm_srai_epi32(_mm_loadu_si128((const __m128i*)normals[axis]), 31);
                const __m128 swap = _mm_and_ps(_mm_castsi128_ps(negative), _mm_xor_ps(low, high));
                near_corner[axis] = _mm_xor_ps(low, swap);
                far_corner[axis] = _mm_xor_ps(high, swap);
            }
            const __m128 zero = _mm_setzero_ps();
            outside = _mm_movemask_ps(_mm_cmpgt_ps(group.classify(near_corner[0], near_corner[1], near_corner[2]), zero));
            inside = _mm_movemask_ps(_mm_cmple_ps(group.classify(far_corner[0], far_corner[1], far_corner[2]), zero));
        }
    };

    // The planes named by `test_mask`, four at a time: `test(group, lanes)` answers those that reject and those that
    // hold the whole of it, which need no test further down the hierarchy.
    template <typename Test>
    ICF EFC_Visible test_planes(u32& test_mask, Test&& test) const
    {
        const u32 active = test_mask & getMask();
        for (u32 first = 0; active >> first; first += 4)
        {
            const u32 lanes = (active >> first) & 15;
            if (!lanes)
                continue;
            const std::pair<u32, u32> verdict = test(groups[first / 4], lanes);
            if (verdict.first & lanes)
            {
                test_mask = 0;
                return fcvNone;
            }
            test_mask &= ~((verdict.second & lanes) << first);
        }
        return test_mask ? fcvPartial : fcvFully;
    }

    PlaneGroup groups[FRUSTUM_MAXPLANES / 4];
    void set(size_t index, const Fplane& plane);

public:
    Fplane planes[FRUSTUM_MAXPLANES]; // to read; written through the functions that keep `groups` in step
    size_t p_count;

public:
    IC void _clear() { p_count = 0; }
    void _add(Fplane& P);
    void _add(const Fvector& P1, const Fvector& P2, const Fvector& P3);

    void SimplifyPoly_AABB(sPoly* P, Fplane& plane);

    void CreateFromPoints(const Fvector* p, size_t count, const Fvector& vBase);
    void CreateFromMatrix(Fmatrix& M, u32 mask);
    void CreateFromPortal(sPoly* poly, const Fvector& vBase, const Fmatrix& view);
    void CreateFromPlanes(Fplane* p, size_t count);

    sPoly* ClipPoly(sPoly& src, sPoly& dest) const;

    u32 getMask() const { return (1 << p_count) - 1; }

    ICF EFC_Visible testSphere(const Fvector& c, float r, u32& test_mask) const
    {
        const __m128 radius = _mm_set1_ps(r);
        return test_planes(test_mask, [&](const PlaneGroup& group, u32) -> std::pair<u32, u32> {
            const SphereLanes sphere(group, c, radius);
            return { sphere.outside, sphere.clear };
        });
    }

    ICF EFC_Visible testAABB(const float* mM, u32& test_mask) const
    {
        return test_planes(test_mask, [&](const PlaneGroup& group, u32) -> std::pair<u32, u32> {
            const BoxLanes box(group, mM);
            return { box.outside, box.inside };
        });
    }

    // The sphere settles most planes, the box the ones the sphere touches.
    ICF EFC_Visible testSAABB(const Fvector& c, float r, const float* mM, u32& test_mask) const
    {
        const __m128 radius = _mm_set1_ps(r);
        return test_planes(test_mask, [&](const PlaneGroup& group, u32 lanes) -> std::pair<u32, u32> {
            const SphereLanes sphere(group, c, radius);
            if ((sphere.outside & lanes) || (sphere.clear & lanes) == lanes)
                return { sphere.outside, sphere.clear };
            const BoxLanes box(group, mM);
            return { box.outside & ~sphere.clear, box.inside | sphere.clear };
        });
    }

    // Which of sixteen boxes are seen, a bit for each.
    u32 see(const CullBoxes& boxes) const { return simd::cull->boxes(&planes[0].n.x, u32(p_count), boxes); }

    ICF bool testSphere_dirty(const Fvector& c, float r) const
    {
        u32 mask = getMask();
        return testSphere(c, r, mask) != fcvNone;
    }

    IC bool testPolyInside(sPoly& src) const
    {
        sPoly d;
        return !!ClipPoly(src, d);
    }
    IC bool testPolyInside(Fvector* p, size_t count) const
    {
        sPoly src(p, count);
        return testPolyInside(src);
    }
};
#pragma pack(pop)
