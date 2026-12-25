// Copyright (c) 2026 Grizzly
// Released under the MIT licence, see License.txt

#pragma once

// One name for the registers of every level (Kernels.h): F is LANES floats, I as many 32-bit numbers, M a yes or a no for
// each. A loop written over them is compiled at four, eight and sixteen lanes. What one level does better in a way of its
// own stands under XR_AVX2 or XR_AVX512.

#ifndef XR_LEVEL
#error "Lanes.h is for the files of xray_kernels()."
#endif

#include <cstddef>
#include <cstdint>
#include <immintrin.h>

#if defined(__AVX512F__)
#define XR_AVX512 1
#define XR_AVX2 1
#elif defined(__AVX2__)
#define XR_AVX512 0
#define XR_AVX2 1
#else
#define XR_AVX512 0
#define XR_AVX2 0
#endif

#ifdef _MSC_VER
#define XR_LANES static __forceinline
#else
#define XR_LANES static inline __attribute__((always_inline))
#endif

namespace simd::XR_LEVEL
{
#if XR_AVX512
using F = __m512;
using I = __m512i;
using M = __mmask16;
constexpr int LANES = 16;

XR_LANES F load(const float* at) { return _mm512_loadu_ps(at); }
XR_LANES I load(const std::int32_t* at) { return _mm512_loadu_si512(at); }
XR_LANES I load(const std::uint32_t* at) { return _mm512_loadu_si512(at); }
XR_LANES void store(float* at, F v) { _mm512_storeu_ps(at, v); }
XR_LANES void store(std::int32_t* at, I v) { _mm512_storeu_si512(at, v); }
XR_LANES void store(std::uint32_t* at, I v) { _mm512_storeu_si512(at, v); }
XR_LANES F all(float v) { return _mm512_set1_ps(v); }
XR_LANES I all(std::int32_t v) { return _mm512_set1_epi32(v); }
XR_LANES I all(std::uint32_t v) { return _mm512_set1_epi32(std::int32_t(v)); }
XR_LANES I count_up() { return _mm512_setr_epi32(0, 1, 2, 3, 4, 5, 6, 7, 8, 9, 10, 11, 12, 13, 14, 15); }

XR_LANES F smaller(F a, F b) { return _mm512_min_ps(a, b); } // as minps: the second when either is not a number
XR_LANES F larger(F a, F b) { return _mm512_max_ps(a, b); }
XR_LANES F root(F a) { return _mm512_sqrt_ps(a); }
XR_LANES F down(F a) { return _mm512_roundscale_ps(a, _MM_FROUND_TO_NEG_INF | _MM_FROUND_NO_EXC); }
XR_LANES F fused(F a, F b, F c) { return _mm512_fmadd_ps(a, b, c); }

XR_LANES I bits_of(F a) { return _mm512_castps_si512(a); }
XR_LANES F float_of(I a) { return _mm512_castsi512_ps(a); }
XR_LANES I to_int(F a) { return _mm512_cvttps_epi32(a); }      // towards zero
XR_LANES I to_nearest(F a) { return _mm512_cvtps_epi32(a); }
XR_LANES F to_float(I a) { return _mm512_cvtepi32_ps(a); }

XR_LANES I plus(I a, I b) { return _mm512_add_epi32(a, b); }
XR_LANES I minus(I a, I b) { return _mm512_sub_epi32(a, b); }
XR_LANES I times(I a, I b) { return _mm512_mullo_epi32(a, b); }
XR_LANES I both(I a, I b) { return _mm512_and_si512(a, b); }
XR_LANES I either(I a, I b) { return _mm512_or_si512(a, b); }
XR_LANES I differ(I a, I b) { return _mm512_xor_si512(a, b); }
XR_LANES I without(I a, I b) { return _mm512_andnot_si512(b, a); }
XR_LANES I smaller(I a, I b) { return _mm512_min_epi32(a, b); }
XR_LANES I larger(I a, I b) { return _mm512_max_epi32(a, b); }
XR_LANES I left(I a, int by) { return _mm512_sll_epi32(a, _mm_cvtsi32_si128(by)); }
XR_LANES I right(I a, int by) { return _mm512_srl_epi32(a, _mm_cvtsi32_si128(by)); }
XR_LANES I right_signed(I a, int by) { return _mm512_sra_epi32(a, _mm_cvtsi32_si128(by)); }

XR_LANES M less(F a, F b) { return _mm512_cmp_ps_mask(a, b, _CMP_LT_OS); }
XR_LANES M less_equal(F a, F b) { return _mm512_cmp_ps_mask(a, b, _CMP_LE_OS); }
XR_LANES M equal(F a, F b) { return _mm512_cmp_ps_mask(a, b, _CMP_EQ_OQ); }
XR_LANES M less(I a, I b) { return _mm512_cmplt_epi32_mask(a, b); }
XR_LANES M equal(I a, I b) { return _mm512_cmpeq_epi32_mask(a, b); }
XR_LANES M m_and(M a, M b) { return M(a & b); }
XR_LANES M m_or(M a, M b) { return M(a | b); }
XR_LANES M m_without(M a, M b) { return M(a & ~b); }
XR_LANES std::uint32_t bits(M a) { return a; }
XR_LANES F choose(M yes, F a, F b) { return _mm512_mask_blend_ps(yes, b, a); } // a where it holds, else b
XR_LANES I choose(M yes, I a, I b) { return _mm512_mask_blend_epi32(yes, b, a); }

XR_LANES F gather(const float* from, I index) { return _mm512_i32gather_ps(index, from, 4); }
XR_LANES I gather(const std::int32_t* from, I index) { return _mm512_i32gather_epi32(index, from, 4); }

#elif XR_AVX2
using F = __m256;
using I = __m256i;
using M = __m256;
constexpr int LANES = 8;

XR_LANES F load(const float* at) { return _mm256_loadu_ps(at); }
XR_LANES I load(const std::int32_t* at) { return _mm256_loadu_si256(reinterpret_cast<const __m256i*>(at)); }
XR_LANES I load(const std::uint32_t* at) { return _mm256_loadu_si256(reinterpret_cast<const __m256i*>(at)); }
XR_LANES void store(float* at, F v) { _mm256_storeu_ps(at, v); }
XR_LANES void store(std::int32_t* at, I v) { _mm256_storeu_si256(reinterpret_cast<__m256i*>(at), v); }
XR_LANES void store(std::uint32_t* at, I v) { _mm256_storeu_si256(reinterpret_cast<__m256i*>(at), v); }
XR_LANES F all(float v) { return _mm256_set1_ps(v); }
XR_LANES I all(std::int32_t v) { return _mm256_set1_epi32(v); }
XR_LANES I all(std::uint32_t v) { return _mm256_set1_epi32(std::int32_t(v)); }
XR_LANES I count_up() { return _mm256_setr_epi32(0, 1, 2, 3, 4, 5, 6, 7); }

XR_LANES F smaller(F a, F b) { return _mm256_min_ps(a, b); } // as minps: the second when either is not a number
XR_LANES F larger(F a, F b) { return _mm256_max_ps(a, b); }
XR_LANES F root(F a) { return _mm256_sqrt_ps(a); }
XR_LANES F down(F a) { return _mm256_floor_ps(a); }
XR_LANES F fused(F a, F b, F c) { return _mm256_fmadd_ps(a, b, c); }

XR_LANES I bits_of(F a) { return _mm256_castps_si256(a); }
XR_LANES F float_of(I a) { return _mm256_castsi256_ps(a); }
XR_LANES I to_int(F a) { return _mm256_cvttps_epi32(a); }      // towards zero
XR_LANES I to_nearest(F a) { return _mm256_cvtps_epi32(a); }
XR_LANES F to_float(I a) { return _mm256_cvtepi32_ps(a); }

XR_LANES I plus(I a, I b) { return _mm256_add_epi32(a, b); }
XR_LANES I minus(I a, I b) { return _mm256_sub_epi32(a, b); }
XR_LANES I times(I a, I b) { return _mm256_mullo_epi32(a, b); }
XR_LANES I both(I a, I b) { return _mm256_and_si256(a, b); }
XR_LANES I either(I a, I b) { return _mm256_or_si256(a, b); }
XR_LANES I differ(I a, I b) { return _mm256_xor_si256(a, b); }
XR_LANES I without(I a, I b) { return _mm256_andnot_si256(b, a); }
XR_LANES I smaller(I a, I b) { return _mm256_min_epi32(a, b); }
XR_LANES I larger(I a, I b) { return _mm256_max_epi32(a, b); }
XR_LANES I left(I a, int by) { return _mm256_sll_epi32(a, _mm_cvtsi32_si128(by)); }
XR_LANES I right(I a, int by) { return _mm256_srl_epi32(a, _mm_cvtsi32_si128(by)); }
XR_LANES I right_signed(I a, int by) { return _mm256_sra_epi32(a, _mm_cvtsi32_si128(by)); }

XR_LANES M less(F a, F b) { return _mm256_cmp_ps(a, b, _CMP_LT_OS); }
XR_LANES M less_equal(F a, F b) { return _mm256_cmp_ps(a, b, _CMP_LE_OS); }
XR_LANES M equal(F a, F b) { return _mm256_cmp_ps(a, b, _CMP_EQ_OQ); }
XR_LANES M less(I a, I b) { return _mm256_castsi256_ps(_mm256_cmpgt_epi32(b, a)); }
XR_LANES M equal(I a, I b) { return _mm256_castsi256_ps(_mm256_cmpeq_epi32(a, b)); }
XR_LANES M m_and(M a, M b) { return _mm256_and_ps(a, b); }
XR_LANES M m_or(M a, M b) { return _mm256_or_ps(a, b); }
XR_LANES M m_without(M a, M b) { return _mm256_andnot_ps(b, a); }
XR_LANES std::uint32_t bits(M a) { return std::uint32_t(_mm256_movemask_ps(a)); }
XR_LANES F choose(M yes, F a, F b) { return _mm256_blendv_ps(b, a, yes); } // a where it holds, else b
XR_LANES I choose(M yes, I a, I b) { return _mm256_blendv_epi8(b, a, _mm256_castps_si256(yes)); }

XR_LANES F gather(const float* from, I index) { return _mm256_i32gather_ps(from, index, 4); }
XR_LANES I gather(const std::int32_t* from, I index) { return _mm256_i32gather_epi32(from, index, 4); }

#else
using F = __m128;
using I = __m128i;
using M = __m128;
constexpr int LANES = 4;

XR_LANES F load(const float* at) { return _mm_loadu_ps(at); }
XR_LANES I load(const std::int32_t* at) { return _mm_loadu_si128(reinterpret_cast<const __m128i*>(at)); }
XR_LANES I load(const std::uint32_t* at) { return _mm_loadu_si128(reinterpret_cast<const __m128i*>(at)); }
XR_LANES void store(float* at, F v) { _mm_storeu_ps(at, v); }
XR_LANES void store(std::int32_t* at, I v) { _mm_storeu_si128(reinterpret_cast<__m128i*>(at), v); }
XR_LANES void store(std::uint32_t* at, I v) { _mm_storeu_si128(reinterpret_cast<__m128i*>(at), v); }
XR_LANES F all(float v) { return _mm_set1_ps(v); }
XR_LANES I all(std::int32_t v) { return _mm_set1_epi32(v); }
XR_LANES I all(std::uint32_t v) { return _mm_set1_epi32(std::int32_t(v)); }
XR_LANES I count_up() { return _mm_setr_epi32(0, 1, 2, 3); }

XR_LANES F choose(M yes, F a, F b) { return _mm_or_ps(_mm_and_ps(yes, a), _mm_andnot_ps(yes, b)); } // a where it holds, else b
XR_LANES I choose(M yes, I a, I b)
{
    const I mask = _mm_castps_si128(yes);
    return _mm_or_si128(_mm_and_si128(mask, a), _mm_andnot_si128(mask, b));
}

XR_LANES F smaller(F a, F b) { return _mm_min_ps(a, b); } // as minps: the second when either is not a number
XR_LANES F larger(F a, F b) { return _mm_max_ps(a, b); }
XR_LANES F root(F a) { return _mm_sqrt_ps(a); }
// (Of numbers a 32-bit one holds.)
XR_LANES F down(F a)
{
    const F whole = _mm_cvtepi32_ps(_mm_cvttps_epi32(a));
    return _mm_sub_ps(whole, _mm_and_ps(_mm_cmplt_ps(a, whole), _mm_set1_ps(1.f)));
}
XR_LANES F fused(F a, F b, F c) { return _mm_add_ps(_mm_mul_ps(a, b), c); }

XR_LANES I bits_of(F a) { return _mm_castps_si128(a); }
XR_LANES F float_of(I a) { return _mm_castsi128_ps(a); }
XR_LANES I to_int(F a) { return _mm_cvttps_epi32(a); }      // towards zero
XR_LANES I to_nearest(F a) { return _mm_cvtps_epi32(a); }
XR_LANES F to_float(I a) { return _mm_cvtepi32_ps(a); }

XR_LANES I plus(I a, I b) { return _mm_add_epi32(a, b); }
XR_LANES I minus(I a, I b) { return _mm_sub_epi32(a, b); }
XR_LANES I times(I a, I b)
{
    const I even = _mm_mul_epu32(a, b), odd = _mm_mul_epu32(_mm_srli_si128(a, 4), _mm_srli_si128(b, 4));
    return _mm_unpacklo_epi32(_mm_shuffle_epi32(even, _MM_SHUFFLE(0, 0, 2, 0)), _mm_shuffle_epi32(odd, _MM_SHUFFLE(0, 0, 2, 0)));
}
XR_LANES I both(I a, I b) { return _mm_and_si128(a, b); }
XR_LANES I either(I a, I b) { return _mm_or_si128(a, b); }
XR_LANES I differ(I a, I b) { return _mm_xor_si128(a, b); }
XR_LANES I without(I a, I b) { return _mm_andnot_si128(b, a); }
XR_LANES I left(I a, int by) { return _mm_sll_epi32(a, _mm_cvtsi32_si128(by)); }
XR_LANES I right(I a, int by) { return _mm_srl_epi32(a, _mm_cvtsi32_si128(by)); }
XR_LANES I right_signed(I a, int by) { return _mm_sra_epi32(a, _mm_cvtsi32_si128(by)); }

XR_LANES M less(F a, F b) { return _mm_cmplt_ps(a, b); }
XR_LANES M less_equal(F a, F b) { return _mm_cmple_ps(a, b); }
XR_LANES M equal(F a, F b) { return _mm_cmpeq_ps(a, b); }
XR_LANES M less(I a, I b) { return _mm_castsi128_ps(_mm_cmpgt_epi32(b, a)); }
XR_LANES M equal(I a, I b) { return _mm_castsi128_ps(_mm_cmpeq_epi32(a, b)); }
XR_LANES M m_and(M a, M b) { return _mm_and_ps(a, b); }
XR_LANES M m_or(M a, M b) { return _mm_or_ps(a, b); }
XR_LANES M m_without(M a, M b) { return _mm_andnot_ps(b, a); }
XR_LANES std::uint32_t bits(M a) { return std::uint32_t(_mm_movemask_ps(a)); }
XR_LANES I smaller(I a, I b) { return choose(less(a, b), a, b); }
XR_LANES I larger(I a, I b) { return choose(less(a, b), b, a); }

template <typename T>
XR_LANES void gather_into(T (&out)[4], const T* from, I index)
{
    alignas(16) std::int32_t at[4];
    _mm_store_si128(reinterpret_cast<__m128i*>(at), index);
    for (int i = 0; i < 4; ++i)
        out[i] = from[at[i]];
}
XR_LANES F gather(const float* from, I index)
{
    alignas(16) float out[4];
    gather_into(out, from, index);
    return _mm_load_ps(out);
}
XR_LANES I gather(const std::int32_t* from, I index)
{
    alignas(16) std::int32_t out[4];
    gather_into(out, from, index);
    return _mm_load_si128(reinterpret_cast<const __m128i*>(out));
}
#endif

// (Clang and GCC have the signs of floats built in.)
#ifdef _MSC_VER
#if XR_AVX512
XR_LANES F operator+(F a, F b) { return _mm512_add_ps(a, b); }
XR_LANES F operator-(F a, F b) { return _mm512_sub_ps(a, b); }
XR_LANES F operator*(F a, F b) { return _mm512_mul_ps(a, b); }
XR_LANES F operator/(F a, F b) { return _mm512_div_ps(a, b); }
#elif XR_AVX2
XR_LANES F operator+(F a, F b) { return _mm256_add_ps(a, b); }
XR_LANES F operator-(F a, F b) { return _mm256_sub_ps(a, b); }
XR_LANES F operator*(F a, F b) { return _mm256_mul_ps(a, b); }
XR_LANES F operator/(F a, F b) { return _mm256_div_ps(a, b); }
#else
XR_LANES F operator+(F a, F b) { return _mm_add_ps(a, b); }
XR_LANES F operator-(F a, F b) { return _mm_sub_ps(a, b); }
XR_LANES F operator*(F a, F b) { return _mm_mul_ps(a, b); }
XR_LANES F operator/(F a, F b) { return _mm_div_ps(a, b); }
#endif
#endif

XR_LANES F positive(F a) { return float_of(both(bits_of(a), all(std::int32_t(0x7fffffff)))); } // without its sign

constexpr std::uint32_t EVERY_LANE = (1u << LANES) - 1;
XR_LANES bool any(M a) { return bits(a) != 0; }
XR_LANES bool every(M a) { return bits(a) == EVERY_LANE; }

// The last ones of an array: `count` numbers, fewer than there are lanes, and zeros after them.
XR_LANES F load_some(const float* at, size_t count)
{
#if XR_AVX512
    return _mm512_maskz_loadu_ps(M((1u << count) - 1), at);
#else
    alignas(32) float out[LANES]{};
    for (size_t i = 0; i < count; ++i)
        out[i] = at[i];
    return load(out);
#endif
}
XR_LANES void store_some(float* at, F v, size_t count)
{
#if XR_AVX512
    _mm512_mask_storeu_ps(at, M((1u << count) - 1), v);
#else
    alignas(32) float out[LANES];
    store(out, v);
    for (size_t i = 0; i < count; ++i)
        at[i] = out[i];
#endif
}
} // namespace simd::XR_LEVEL
