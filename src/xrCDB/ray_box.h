// Copyright (c) 2026 Grizzly
// Released under the MIT licence, see License.txt

#pragma once

#include <limits>
#include <xmmintrin.h>

// A ray against axis-aligned boxes: the slab test over the three axes at once. Lane 3 of the box never takes part.
class RayBox
{
    __m128 pos;
    __m128 inv_dir;

    static ICF __m128 load(const Fvector& v) { return _mm_setr_ps(v.x, v.y, v.z, 0.f); }

public:
    RayBox(const Fvector& start, const Fvector& dir) : pos(load(start)), inv_dir(_mm_div_ps(_mm_set1_ps(1.f), load(dir)))
    {
    }

    // `dist` is where the ray enters the box, negative from inside it.
    ICF bool hit(const __m128 box_min, const __m128 box_max, float& dist) const
    {
        const __m128 plus_inf = _mm_set1_ps(std::numeric_limits<float>::infinity());
        const __m128 minus_inf = _mm_set1_ps(-std::numeric_limits<float>::infinity());

        const __m128 l1 = _mm_mul_ps(_mm_sub_ps(box_min, pos), inv_dir);
        const __m128 l2 = _mm_mul_ps(_mm_sub_ps(box_max, pos), inv_dir);

        // The infinity stands second on purpose: a NaN (0 * inf, a ray in the plane of a side) becomes it.
        __m128 far_ = _mm_max_ps(_mm_min_ps(l1, plus_inf), _mm_min_ps(l2, plus_inf));
        __m128 near_ = _mm_min_ps(_mm_max_ps(l1, minus_inf), _mm_max_ps(l2, minus_inf));

        far_ = _mm_min_ss(_mm_min_ss(far_, _mm_shuffle_ps(far_, far_, _MM_SHUFFLE(1, 1, 1, 1))), _mm_movehl_ps(far_, far_));
        near_ = _mm_max_ss(_mm_max_ss(near_, _mm_shuffle_ps(near_, near_, _MM_SHUFFLE(1, 1, 1, 1))), _mm_movehl_ps(near_, near_));

        _mm_store_ss(&dist, near_);
        return _mm_comige_ss(far_, _mm_setzero_ps()) & _mm_comige_ss(far_, near_);
    }
};
