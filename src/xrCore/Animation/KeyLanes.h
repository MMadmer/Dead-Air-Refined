// Copyright (c) 2026 Grizzly
// Released under the MIT licence, see License.txt
#pragma once

#include <emmintrin.h>

// The keys of four bones side by side.
struct TurnLanes
{
    __m128 x, y, z, w;
};

struct PlaceLanes
{
    __m128 x, y, z;
};

struct KeyLanes
{
    TurnLanes turn;
    PlaceLanes place;
};

// From one key to another by a share, of all four bones or of each. The turn is a spherical interpolation without
// trigonometry: the series of D. Eberly, "A Fast and Accurate Algorithm for Computing SLERP", eight terms for the shares of
// both ends. It is off by 2e-5 at most, for two keys a right angle apart, and by less than the step of a stored key for
// neighbours in a clip. With nothing of the other end it gives the first one bit for bit.
class Between
{
public:
    explicit Between(const float share) : Between(_mm_set1_ps(share)) {}
    explicit Between(const __m128 shares) : m_from(_mm_sub_ps(_mm_set1_ps(1.f), shares)), m_to(shares)
    {
        constexpr float last = 1.90110745351730037f;
        static constexpr float u[terms] = {1.f / (1 * 3), 1.f / (2 * 5), 1.f / (3 * 7), 1.f / (4 * 9), 1.f / (5 * 11),
            1.f / (6 * 13), 1.f / (7 * 15), last / (8 * 17)};
        static constexpr float v[terms] = {1.f / 3, 2.f / 5, 3.f / 7, 4.f / 9, 5.f / 11, 6.f / 13, 7.f / 15, last * 8 / 17};
        const __m128 from_square = _mm_mul_ps(m_from, m_from), to_square = _mm_mul_ps(m_to, m_to);
        for (int i = 0; i < terms; ++i)
        {
            m_from_terms[i] = _mm_sub_ps(_mm_mul_ps(_mm_set1_ps(u[i]), from_square), _mm_set1_ps(v[i]));
            m_to_terms[i] = _mm_sub_ps(_mm_mul_ps(_mm_set1_ps(u[i]), to_square), _mm_set1_ps(v[i]));
        }
    }

    // The shorter way round.
    TurnLanes operator()(const TurnLanes& a, const TurnLanes& b) const
    {
        const __m128 cosine = cosine_of(a, b);
        return mixed(a, b, shares(cosine, _mm_and_ps(cosine, _mm_set1_ps(-0.f))));
    }

    // The way round the signs of the two tell: it may grow past a half of a turn and does not leap to the other side then.
    // Two thirds of a turn are the most.
    TurnLanes along(const TurnLanes& a, const TurnLanes& b) const
    {
        const __m128 cosine = cosine_of(a, b);
        const __m128 too_far = _mm_cmplt_ps(cosine, _mm_set1_ps(-0.5f));
        Shares part = shares(cosine, _mm_and_ps(too_far, _mm_set1_ps(-0.f)));
        // The series is made for the shorter way: past it the turn keeps its length by this.
        const __m128 both = _mm_mul_ps(_mm_mul_ps(part.from, part.to), cosine);
        const __m128 squares = _mm_add_ps(_mm_mul_ps(part.from, part.from), _mm_mul_ps(part.to, part.to));
        const __m128 size = _mm_div_ps(_mm_set1_ps(1.f), _mm_sqrt_ps(_mm_add_ps(squares, _mm_add_ps(both, both))));
        part.from = _mm_mul_ps(part.from, size);
        part.to = _mm_mul_ps(part.to, size);
        return mixed(a, b, part);
    }

    PlaceLanes operator()(const PlaceLanes& a, const PlaceLanes& b) const
    {
        const auto mix = [&](const __m128 p, const __m128 q) {
            return _mm_add_ps(_mm_mul_ps(p, m_from), _mm_mul_ps(q, m_to));
        };
        return {mix(a.x, b.x), mix(a.y, b.y), mix(a.z, b.z)};
    }

    KeyLanes operator()(const KeyLanes& a, const KeyLanes& b) const
    {
        return {(*this)(a.turn, b.turn), (*this)(a.place, b.place)};
    }

    static __m128 cosine_of(const TurnLanes& a, const TurnLanes& b)
    {
        return _mm_add_ps(_mm_add_ps(_mm_mul_ps(a.x, b.x), _mm_mul_ps(a.z, b.z)),
            _mm_add_ps(_mm_mul_ps(a.y, b.y), _mm_mul_ps(a.w, b.w)));
    }

private:
    struct Shares
    {
        __m128 from, to;
    };

    // `sign`: of the bones whose second key is taken by the other of its two signs.
    Shares shares(const __m128 cosine, const __m128 sign) const
    {
        const __m128 one = _mm_set1_ps(1.f);
        const __m128 less = _mm_sub_ps(_mm_xor_ps(cosine, sign), one);
        __m128 from = one, to = one;
        for (int i = terms - 1; i >= 0; --i)
        {
            from = _mm_add_ps(one, _mm_mul_ps(_mm_mul_ps(m_from_terms[i], less), from));
            to = _mm_add_ps(one, _mm_mul_ps(_mm_mul_ps(m_to_terms[i], less), to));
        }
        return {_mm_mul_ps(m_from, from), _mm_xor_ps(_mm_mul_ps(m_to, to), sign)};
    }

    static TurnLanes mixed(const TurnLanes& a, const TurnLanes& b, const Shares& part)
    {
        const auto mix = [&](const __m128 p, const __m128 q) {
            return _mm_add_ps(_mm_mul_ps(p, part.from), _mm_mul_ps(q, part.to));
        };
        return {mix(a.x, b.x), mix(a.y, b.y), mix(a.z, b.z), mix(a.w, b.w)};
    }

    static constexpr int terms = 8;
    __m128 m_from, m_to;
    __m128 m_from_terms[terms], m_to_terms[terms];
};
