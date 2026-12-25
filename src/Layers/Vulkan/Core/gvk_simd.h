// Copyright (c) 2026 Grizzly
// Released under the MIT licence, see License.txt
//
// Four-wide math of the Vulkan renderer: the vector, matrix and packing functions the renderer uses, with the
// conventions and the results of DirectXMath (row vectors, row-major matrices, left-handed projections, the same
// order of every floating point operation). The naming rule and the table of former names are in
// docs/dead-air/vulkan-native/MATH.md.
//
// The instruction set follows the build the way DirectXMath does: SSE2 as the baseline, the SSE4.1 forms with AVX,
// fused multiply-add with AVX2, the hardware half conversion with AVX2 or F16C.
#pragma once

#include <immintrin.h>

#include <cstddef>
#include <cstdint>

#if defined(__AVX2__)
#define GVK_SIMD_FMA3 1
#endif
#if defined(__AVX2__) || defined(__F16C__)
#define GVK_SIMD_F16C 1
#endif
#if defined(__AVX__) || defined(GVK_SIMD_FMA3) || defined(GVK_SIMD_F16C)
#define GVK_SIMD_SSE4 1
#endif

#if defined(_M_X64) || defined(_M_IX86)
#define GVK_SIMD_CALL __vectorcall
#define GVK_SIMD_BY_VALUE 1
#else
#define GVK_SIMD_CALL
#endif

#if defined(GVK_SIMD_FMA3)
#define GVK_SIMD_FMADD(a, b, c) _mm_fmadd_ps((a), (b), (c))
#define GVK_SIMD_FNMADD(a, b, c) _mm_fnmadd_ps((a), (b), (c))
#else
#define GVK_SIMD_FMADD(a, b, c) _mm_add_ps(_mm_mul_ps((a), (b)), (c))
#define GVK_SIMD_FNMADD(a, b, c) _mm_sub_ps((c), _mm_mul_ps((a), (b)))
#endif

#define GVK_SIMD_SPLAT(v, i) _mm_shuffle_ps((v), (v), _MM_SHUFFLE(i, i, i, i))

namespace gvk::simd
{
// Four floats in one register.
using Vec4 = __m128;
// The first to sixth vector parameter of a function, passed in registers where the convention does it.
using Vec4Arg = const Vec4;
using Half = uint16_t;

#if defined(_MSC_VER)
#endif

struct Float2
{
    float x;
    float y;

    Float2() = default;
    constexpr Float2(float x_, float y_) noexcept : x(x_), y(y_) {}
    explicit Float2(const float* p) noexcept : x(p[0]), y(p[1]) {}
};

struct Float3
{
    float x;
    float y;
    float z;

    Float3() = default;
    constexpr Float3(float x_, float y_, float z_) noexcept : x(x_), y(y_), z(z_) {}
    explicit Float3(const float* p) noexcept : x(p[0]), y(p[1]), z(p[2]) {}
};

struct Float4
{
    float x;
    float y;
    float z;
    float w;

    Float4() = default;
    constexpr Float4(float x_, float y_, float z_, float w_) noexcept : x(x_), y(y_), z(z_), w(w_) {}
    explicit Float4(const float* p) noexcept : x(p[0]), y(p[1]), z(p[2]), w(p[3]) {}
};

// Sixteen floats, row-major, without alignment: the layout of the engine's Fmatrix.
struct Float4x4
{
    float m[4][4];

    Float4x4() = default;
    constexpr Float4x4(float m00, float m01, float m02, float m03, float m10, float m11, float m12, float m13, float m20,
        float m21, float m22, float m23, float m30, float m31, float m32, float m33) noexcept
        : m{{m00, m01, m02, m03}, {m10, m11, m12, m13}, {m20, m21, m22, m23}, {m30, m31, m32, m33}}
    {
    }
    explicit Float4x4(const float* p) noexcept { std::memcpy(m, p, sizeof(m)); }

    float operator()(size_t row, size_t column) const noexcept { return m[row][column]; }
    float& operator()(size_t row, size_t column) noexcept { return m[row][column]; }
};

#if defined(_MSC_VER)
#endif

struct Mat4;
// The first matrix parameter of a function.
#if defined(GVK_SIMD_BY_VALUE)
using Mat4Arg = const Mat4;
#else
using Mat4Arg = const Mat4&;
#endif

// Four rows of four floats in registers.
struct alignas(16) Mat4
{
    Vec4 r[4];

    Mat4() = default;
    Mat4(const Mat4&) = default;
    Mat4& operator=(const Mat4&) = default;
    Mat4(Mat4&&) = default;
    Mat4& operator=(Mat4&&) = default;

    constexpr Mat4(Vec4Arg r0, Vec4Arg r1, Vec4Arg r2, const Vec4& r3) noexcept : r{r0, r1, r2, r3} {}
    Mat4(float m00, float m01, float m02, float m03, float m10, float m11, float m12, float m13, float m20, float m21,
        float m22, float m23, float m30, float m31, float m32, float m33) noexcept
    {
        r[0] = _mm_set_ps(m03, m02, m01, m00);
        r[1] = _mm_set_ps(m13, m12, m11, m10);
        r[2] = _mm_set_ps(m23, m22, m21, m20);
        r[3] = _mm_set_ps(m33, m32, m31, m30);
    }
    explicit Mat4(const float* p) noexcept
    {
        r[0] = _mm_loadu_ps(p);
        r[1] = _mm_loadu_ps(p + 4);
        r[2] = _mm_loadu_ps(p + 8);
        r[3] = _mm_loadu_ps(p + 12);
    }

    Mat4 GVK_SIMD_CALL operator*(Mat4Arg m) const noexcept;
    Mat4& GVK_SIMD_CALL operator*=(Mat4Arg m) noexcept;
};

namespace detail
{
// Bit mask of the first three lanes.
inline Vec4 GVK_SIMD_CALL Mask3() noexcept { return _mm_castsi128_ps(_mm_set_epi32(0, -1, -1, -1)); }
inline Vec4 GVK_SIMD_CALL MaskY() noexcept { return _mm_castsi128_ps(_mm_set_epi32(0, 0, -1, 0)); }
inline Vec4 GVK_SIMD_CALL MaskZ() noexcept { return _mm_castsi128_ps(_mm_set_epi32(0, -1, 0, 0)); }
inline Vec4 GVK_SIMD_CALL One() noexcept { return _mm_set_ps1(1.0f); }

inline Vec4 GVK_SIMD_CALL Select(Vec4Arg v1, Vec4Arg v2, Vec4Arg control) noexcept
{
    const Vec4 t1 = _mm_andnot_ps(control, v1);
    const Vec4 t2 = _mm_and_ps(v2, control);
    return _mm_or_ps(t1, t2);
}
} // namespace detail

// Load and store.
inline Vec4 GVK_SIMD_CALL LoadFloat2(const Float2* p) noexcept
{
    return _mm_castpd_ps(_mm_load_sd(reinterpret_cast<const double*>(p)));
}

inline Vec4 GVK_SIMD_CALL LoadFloat3(const Float3* p) noexcept
{
    const __m128 xy = _mm_castpd_ps(_mm_load_sd(reinterpret_cast<const double*>(p)));
    const __m128 z = _mm_load_ss(&p->z);
    return _mm_movelh_ps(xy, z);
}

inline Vec4 GVK_SIMD_CALL LoadFloat4(const Float4* p) noexcept { return _mm_loadu_ps(&p->x); }

inline Mat4 GVK_SIMD_CALL LoadFloat4x4(const Float4x4* p) noexcept
{
    Mat4 m;
    m.r[0] = _mm_loadu_ps(p->m[0]);
    m.r[1] = _mm_loadu_ps(p->m[1]);
    m.r[2] = _mm_loadu_ps(p->m[2]);
    m.r[3] = _mm_loadu_ps(p->m[3]);
    return m;
}

inline void GVK_SIMD_CALL StoreFloat3(Float3* p, Vec4Arg v) noexcept
{
    _mm_store_sd(reinterpret_cast<double*>(p), _mm_castps_pd(v));
    _mm_store_ss(&p->z, GVK_SIMD_SPLAT(v, 2));
}

inline void GVK_SIMD_CALL StoreFloat4(Float4* p, Vec4Arg v) noexcept { _mm_storeu_ps(&p->x, v); }

inline void GVK_SIMD_CALL StoreFloat4x4(Float4x4* p, Mat4Arg m) noexcept
{
    _mm_storeu_ps(p->m[0], m.r[0]);
    _mm_storeu_ps(p->m[1], m.r[1]);
    _mm_storeu_ps(p->m[2], m.r[2]);
    _mm_storeu_ps(p->m[3], m.r[3]);
}

// Components.
inline Vec4 GVK_SIMD_CALL Set(float x, float y, float z, float w) noexcept { return _mm_set_ps(w, z, y, x); }

inline float GVK_SIMD_CALL GetX(Vec4Arg v) noexcept { return _mm_cvtss_f32(v); }

inline float GVK_SIMD_CALL GetW(Vec4Arg v) noexcept { return _mm_cvtss_f32(GVK_SIMD_SPLAT(v, 3)); }

inline Vec4 GVK_SIMD_CALL SetW(Vec4Arg v, float w) noexcept
{
#if defined(GVK_SIMD_SSE4)
    return _mm_insert_ps(v, _mm_set_ss(w), 0x30);
#else
    Vec4 result = _mm_shuffle_ps(v, v, _MM_SHUFFLE(0, 2, 1, 3));
    result = _mm_move_ss(result, _mm_set_ss(w));
    return _mm_shuffle_ps(result, result, _MM_SHUFFLE(0, 2, 1, 3));
#endif
}

inline Vec4 GVK_SIMD_CALL SplatW(Vec4Arg v) noexcept { return GVK_SIMD_SPLAT(v, 3); }

// Arithmetic. Negation is a subtraction from zero, as in DirectXMath, so the negation of +0 is +0.
inline Vec4 GVK_SIMD_CALL Add(Vec4Arg a, Vec4Arg b) noexcept { return _mm_add_ps(a, b); }
inline Vec4 GVK_SIMD_CALL Sub(Vec4Arg a, Vec4Arg b) noexcept { return _mm_sub_ps(a, b); }
inline Vec4 GVK_SIMD_CALL Mul(Vec4Arg a, Vec4Arg b) noexcept { return _mm_mul_ps(a, b); }
inline Vec4 GVK_SIMD_CALL Div(Vec4Arg a, Vec4Arg b) noexcept { return _mm_div_ps(a, b); }
inline Vec4 GVK_SIMD_CALL Scale(Vec4Arg v, float s) noexcept { return _mm_mul_ps(_mm_set_ps1(s), v); }
inline Vec4 GVK_SIMD_CALL Negate(Vec4Arg v) noexcept { return _mm_sub_ps(_mm_setzero_ps(), v); }

// (To the compilers of other systems a register is a vector by itself, with these signs of its own.)
#ifdef _MSC_VER
inline Vec4 GVK_SIMD_CALL operator+(Vec4Arg v) noexcept { return v; }
inline Vec4 GVK_SIMD_CALL operator-(Vec4Arg v) noexcept { return Negate(v); }
inline Vec4& GVK_SIMD_CALL operator+=(Vec4& a, Vec4Arg b) noexcept { return a = Add(a, b); }
inline Vec4& GVK_SIMD_CALL operator-=(Vec4& a, Vec4Arg b) noexcept { return a = Sub(a, b); }
inline Vec4& GVK_SIMD_CALL operator*=(Vec4& a, Vec4Arg b) noexcept { return a = Mul(a, b); }
inline Vec4& GVK_SIMD_CALL operator/=(Vec4& a, Vec4Arg b) noexcept { return a = Div(a, b); }
inline Vec4& operator*=(Vec4& v, const float s) noexcept { return v = Scale(v, s); }
inline Vec4& operator/=(Vec4& v, const float s) noexcept { return v = Div(v, _mm_set_ps1(s)); }
inline Vec4 GVK_SIMD_CALL operator+(Vec4Arg a, Vec4Arg b) noexcept { return Add(a, b); }
inline Vec4 GVK_SIMD_CALL operator-(Vec4Arg a, Vec4Arg b) noexcept { return Sub(a, b); }
inline Vec4 GVK_SIMD_CALL operator*(Vec4Arg a, Vec4Arg b) noexcept { return Mul(a, b); }
inline Vec4 GVK_SIMD_CALL operator/(Vec4Arg a, Vec4Arg b) noexcept { return Div(a, b); }
inline Vec4 GVK_SIMD_CALL operator*(Vec4Arg v, float s) noexcept { return Scale(v, s); }
inline Vec4 GVK_SIMD_CALL operator*(float s, Vec4Arg v) noexcept { return Scale(v, s); }
inline Vec4 GVK_SIMD_CALL operator/(Vec4Arg v, float s) noexcept { return Div(v, _mm_set_ps1(s)); }
#endif

// Dot products, lengths and the cross product. The result is replicated into every lane.
inline Vec4 GVK_SIMD_CALL Dot3(Vec4Arg a, Vec4Arg b) noexcept
{
#if defined(GVK_SIMD_SSE4)
    return _mm_dp_ps(a, b, 0x7f);
#else
    Vec4 dot = _mm_mul_ps(a, b);
    Vec4 t = _mm_shuffle_ps(dot, dot, _MM_SHUFFLE(2, 1, 2, 1));
    dot = _mm_add_ss(dot, t);
    t = GVK_SIMD_SPLAT(t, 1);
    dot = _mm_add_ss(dot, t);
    return GVK_SIMD_SPLAT(dot, 0);
#endif
}

inline Vec4 GVK_SIMD_CALL Dot4(Vec4Arg a, Vec4Arg b) noexcept
{
#if defined(GVK_SIMD_SSE4)
    return _mm_dp_ps(a, b, 0xff);
#else
    Vec4 t2 = b;
    Vec4 t = _mm_mul_ps(a, t2);
    // X to the Z lane and Y to the W lane, then the pairwise sums.
    t2 = _mm_shuffle_ps(t2, t, _MM_SHUFFLE(1, 0, 0, 0));
    t2 = _mm_add_ps(t2, t);
    t = _mm_shuffle_ps(t, t2, _MM_SHUFFLE(0, 3, 0, 0));
    t = _mm_add_ps(t, t2);
    return GVK_SIMD_SPLAT(t, 2);
#endif
}

inline Vec4 GVK_SIMD_CALL Length3(Vec4Arg v) noexcept
{
#if defined(GVK_SIMD_SSE4)
    return _mm_sqrt_ps(_mm_dp_ps(v, v, 0x7f));
#else
    Vec4 lengthSq = _mm_mul_ps(v, v);
    Vec4 t = _mm_shuffle_ps(lengthSq, lengthSq, _MM_SHUFFLE(1, 2, 1, 2));
    lengthSq = _mm_add_ss(lengthSq, t);
    t = GVK_SIMD_SPLAT(t, 1);
    lengthSq = _mm_add_ss(lengthSq, t);
    return _mm_sqrt_ps(GVK_SIMD_SPLAT(lengthSq, 0));
#endif
}

inline Vec4 GVK_SIMD_CALL Length2(Vec4Arg v) noexcept
{
#if defined(GVK_SIMD_SSE4)
    return _mm_sqrt_ps(_mm_dp_ps(v, v, 0x3f));
#else
    Vec4 lengthSq = _mm_mul_ps(v, v);
    const Vec4 t = GVK_SIMD_SPLAT(lengthSq, 1);
    lengthSq = _mm_add_ss(lengthSq, t);
    return _mm_sqrt_ps(GVK_SIMD_SPLAT(lengthSq, 0));
#endif
}

// A zero vector stays zero, an infinite one becomes a quiet NaN.
inline Vec4 GVK_SIMD_CALL Normalize3(Vec4Arg v) noexcept
{
#if defined(GVK_SIMD_SSE4)
    Vec4 lengthSq = _mm_dp_ps(v, v, 0x7f);
#else
    Vec4 lengthSq = _mm_mul_ps(v, v);
    Vec4 t = _mm_shuffle_ps(lengthSq, lengthSq, _MM_SHUFFLE(2, 1, 2, 1));
    lengthSq = _mm_add_ss(lengthSq, t);
    t = GVK_SIMD_SPLAT(t, 1);
    lengthSq = _mm_add_ss(lengthSq, t);
    lengthSq = GVK_SIMD_SPLAT(lengthSq, 0);
#endif
    Vec4 result = _mm_sqrt_ps(lengthSq);
    Vec4 zeroMask = _mm_setzero_ps();
    zeroMask = _mm_cmpneq_ps(zeroMask, result);
    lengthSq = _mm_cmpneq_ps(lengthSq, _mm_castsi128_ps(_mm_set1_epi32(0x7F800000)));
    result = _mm_div_ps(v, result);
    result = _mm_and_ps(result, zeroMask);
    const Vec4 nan = _mm_castsi128_ps(_mm_set1_epi32(0x7FC00000));
    const Vec4 t1 = _mm_andnot_ps(lengthSq, nan);
    const Vec4 t2 = _mm_and_ps(result, lengthSq);
    return _mm_or_ps(t1, t2);
}

inline Vec4 GVK_SIMD_CALL Cross3(Vec4Arg a, Vec4Arg b) noexcept
{
    Vec4 t1 = _mm_shuffle_ps(a, a, _MM_SHUFFLE(3, 0, 2, 1));
    Vec4 t2 = _mm_shuffle_ps(b, b, _MM_SHUFFLE(3, 1, 0, 2));
    Vec4 result = _mm_mul_ps(t1, t2);
    t1 = _mm_shuffle_ps(t1, t1, _MM_SHUFFLE(3, 0, 2, 1));
    t2 = _mm_shuffle_ps(t2, t2, _MM_SHUFFLE(3, 1, 0, 2));
    result = GVK_SIMD_FNMADD(t1, t2, result);
    return _mm_and_ps(result, detail::Mask3());
}

// Planes are (normal, distance): the distance of a point is the dot product with its w set to one.
inline Vec4 GVK_SIMD_CALL PlaneDotCoord(Vec4Arg plane, Vec4Arg v) noexcept
{
    const Vec4 select1110 = _mm_castsi128_ps(_mm_set_epi32(0, -1, -1, -1));
    return Dot4(plane, detail::Select(detail::One(), v, select1110));
}

inline Vec4 GVK_SIMD_CALL PlaneDotNormal(Vec4Arg plane, Vec4Arg v) noexcept { return Dot3(plane, v); }

// Transforms of a row vector by a matrix.
inline Vec4 GVK_SIMD_CALL Transform3(Vec4Arg v, Mat4Arg m) noexcept
{
    Vec4 result = GVK_SIMD_SPLAT(v, 2);
    result = GVK_SIMD_FMADD(result, m.r[2], m.r[3]);
    Vec4 t = GVK_SIMD_SPLAT(v, 1);
    result = GVK_SIMD_FMADD(t, m.r[1], result);
    t = GVK_SIMD_SPLAT(v, 0);
    return GVK_SIMD_FMADD(t, m.r[0], result);
}

inline Vec4 GVK_SIMD_CALL TransformNormal3(Vec4Arg v, Mat4Arg m) noexcept
{
    Vec4 result = GVK_SIMD_SPLAT(v, 2);
    result = _mm_mul_ps(result, m.r[2]);
    Vec4 t = GVK_SIMD_SPLAT(v, 1);
    result = GVK_SIMD_FMADD(t, m.r[1], result);
    t = GVK_SIMD_SPLAT(v, 0);
    return GVK_SIMD_FMADD(t, m.r[0], result);
}

// Transforms a stream of points and divides each by the w it comes out with. The streams may be the same.
inline Float3* GVK_SIMD_CALL TransformCoordStream3(Float3* out, size_t outStride, const Float3* in, size_t inStride,
    size_t count, Mat4Arg m) noexcept
{
    auto src = reinterpret_cast<const uint8_t*>(in);
    auto dst = reinterpret_cast<uint8_t*>(out);
    const Vec4 row0 = m.r[0];
    const Vec4 row1 = m.r[1];
    const Vec4 row2 = m.r[2];
    const Vec4 row3 = m.r[3];

    for (size_t i = 0; i < count; ++i)
    {
        const Vec4 v = LoadFloat3(reinterpret_cast<const Float3*>(src));
        src += inStride;

        const Vec4 z = GVK_SIMD_SPLAT(v, 2);
        const Vec4 y = GVK_SIMD_SPLAT(v, 1);
        const Vec4 x = GVK_SIMD_SPLAT(v, 0);

        Vec4 t = GVK_SIMD_FMADD(z, row2, row3);
        const Vec4 t2 = _mm_mul_ps(y, row1);
        const Vec4 t3 = _mm_mul_ps(x, row0);
        t = _mm_add_ps(t, t2);
        t = _mm_add_ps(t, t3);

        const Vec4 w = GVK_SIMD_SPLAT(t, 3);
        t = _mm_div_ps(t, w);

        StoreFloat3(reinterpret_cast<Float3*>(dst), t);
        dst += outStride;
    }
    return out;
}

// Matrices.
inline Mat4 GVK_SIMD_CALL Mul(Mat4Arg a, const Mat4& b) noexcept
{
    Mat4 result;
    for (int i = 0; i < 4; ++i)
    {
        const Vec4 row = a.r[i];
        Vec4 x = GVK_SIMD_SPLAT(row, 0);
        Vec4 y = GVK_SIMD_SPLAT(row, 1);
        Vec4 z = GVK_SIMD_SPLAT(row, 2);
        Vec4 w = GVK_SIMD_SPLAT(row, 3);
#if defined(GVK_SIMD_FMA3)
        // The fused form pairs the products as the original does with AVX2.
        const Vec4 c0 = _mm_mul_ps(x, b.r[0]);
        const Vec4 c2 = _mm_fmadd_ps(y, b.r[1], c0);
        const Vec4 c4 = _mm_mul_ps(z, b.r[2]);
        const Vec4 c6 = _mm_fmadd_ps(w, b.r[3], c4);
        result.r[i] = _mm_add_ps(c2, c6);
#else
        x = _mm_mul_ps(x, b.r[0]);
        y = _mm_mul_ps(y, b.r[1]);
        z = _mm_mul_ps(z, b.r[2]);
        w = _mm_mul_ps(w, b.r[3]);
        // A binary tree of additions keeps the cumulative error down.
        x = _mm_add_ps(x, z);
        y = _mm_add_ps(y, w);
        result.r[i] = _mm_add_ps(x, y);
#endif
    }
    return result;
}

inline Mat4 GVK_SIMD_CALL Mat4::operator*(Mat4Arg m) const noexcept { return Mul(*this, m); }

inline Mat4& GVK_SIMD_CALL Mat4::operator*=(Mat4Arg m) noexcept
{
    *this = Mul(*this, m);
    return *this;
}

inline Mat4 GVK_SIMD_CALL Transpose(Mat4Arg m) noexcept
{
    const Vec4 t1 = _mm_shuffle_ps(m.r[0], m.r[1], _MM_SHUFFLE(1, 0, 1, 0));
    const Vec4 t3 = _mm_shuffle_ps(m.r[0], m.r[1], _MM_SHUFFLE(3, 2, 3, 2));
    const Vec4 t2 = _mm_shuffle_ps(m.r[2], m.r[3], _MM_SHUFFLE(1, 0, 1, 0));
    const Vec4 t4 = _mm_shuffle_ps(m.r[2], m.r[3], _MM_SHUFFLE(3, 2, 3, 2));
    Mat4 result;
    result.r[0] = _mm_shuffle_ps(t1, t2, _MM_SHUFFLE(2, 0, 2, 0));
    result.r[1] = _mm_shuffle_ps(t1, t2, _MM_SHUFFLE(3, 1, 3, 1));
    result.r[2] = _mm_shuffle_ps(t3, t4, _MM_SHUFFLE(2, 0, 2, 0));
    result.r[3] = _mm_shuffle_ps(t3, t4, _MM_SHUFFLE(3, 1, 3, 1));
    return result;
}

// The inverse by cofactors. The determinant, replicated into every lane, is returned through determinant if it is given.
inline Mat4 GVK_SIMD_CALL Inverse(Vec4* determinant, Mat4Arg m) noexcept
{
    const Mat4 mt = Transpose(m);

    Vec4 v00 = _mm_shuffle_ps(mt.r[2], mt.r[2], _MM_SHUFFLE(1, 1, 0, 0));
    Vec4 v10 = _mm_shuffle_ps(mt.r[3], mt.r[3], _MM_SHUFFLE(3, 2, 3, 2));
    Vec4 v01 = _mm_shuffle_ps(mt.r[0], mt.r[0], _MM_SHUFFLE(1, 1, 0, 0));
    Vec4 v11 = _mm_shuffle_ps(mt.r[1], mt.r[1], _MM_SHUFFLE(3, 2, 3, 2));
    Vec4 v02 = _mm_shuffle_ps(mt.r[2], mt.r[0], _MM_SHUFFLE(2, 0, 2, 0));
    Vec4 v12 = _mm_shuffle_ps(mt.r[3], mt.r[1], _MM_SHUFFLE(3, 1, 3, 1));

    Vec4 d0 = _mm_mul_ps(v00, v10);
    Vec4 d1 = _mm_mul_ps(v01, v11);
    Vec4 d2 = _mm_mul_ps(v02, v12);

    v00 = _mm_shuffle_ps(mt.r[2], mt.r[2], _MM_SHUFFLE(3, 2, 3, 2));
    v10 = _mm_shuffle_ps(mt.r[3], mt.r[3], _MM_SHUFFLE(1, 1, 0, 0));
    v01 = _mm_shuffle_ps(mt.r[0], mt.r[0], _MM_SHUFFLE(3, 2, 3, 2));
    v11 = _mm_shuffle_ps(mt.r[1], mt.r[1], _MM_SHUFFLE(1, 1, 0, 0));
    v02 = _mm_shuffle_ps(mt.r[2], mt.r[0], _MM_SHUFFLE(3, 1, 3, 1));
    v12 = _mm_shuffle_ps(mt.r[3], mt.r[1], _MM_SHUFFLE(2, 0, 2, 0));

    d0 = GVK_SIMD_FNMADD(v00, v10, d0);
    d1 = GVK_SIMD_FNMADD(v01, v11, d1);
    d2 = GVK_SIMD_FNMADD(v02, v12, d2);

    v11 = _mm_shuffle_ps(d0, d2, _MM_SHUFFLE(1, 1, 3, 1));
    v00 = _mm_shuffle_ps(mt.r[1], mt.r[1], _MM_SHUFFLE(1, 0, 2, 1));
    v10 = _mm_shuffle_ps(v11, d0, _MM_SHUFFLE(0, 3, 0, 2));
    v01 = _mm_shuffle_ps(mt.r[0], mt.r[0], _MM_SHUFFLE(0, 1, 0, 2));
    v11 = _mm_shuffle_ps(v11, d0, _MM_SHUFFLE(2, 1, 2, 1));

    Vec4 v13 = _mm_shuffle_ps(d1, d2, _MM_SHUFFLE(3, 3, 3, 1));
    v02 = _mm_shuffle_ps(mt.r[3], mt.r[3], _MM_SHUFFLE(1, 0, 2, 1));
    v12 = _mm_shuffle_ps(v13, d1, _MM_SHUFFLE(0, 3, 0, 2));
    Vec4 v03 = _mm_shuffle_ps(mt.r[2], mt.r[2], _MM_SHUFFLE(0, 1, 0, 2));
    v13 = _mm_shuffle_ps(v13, d1, _MM_SHUFFLE(2, 1, 2, 1));

    Vec4 c0 = _mm_mul_ps(v00, v10);
    Vec4 c2 = _mm_mul_ps(v01, v11);
    Vec4 c4 = _mm_mul_ps(v02, v12);
    Vec4 c6 = _mm_mul_ps(v03, v13);

    v11 = _mm_shuffle_ps(d0, d2, _MM_SHUFFLE(0, 0, 1, 0));
    v00 = _mm_shuffle_ps(mt.r[1], mt.r[1], _MM_SHUFFLE(2, 1, 3, 2));
    v10 = _mm_shuffle_ps(d0, v11, _MM_SHUFFLE(2, 1, 0, 3));
    v01 = _mm_shuffle_ps(mt.r[0], mt.r[0], _MM_SHUFFLE(1, 3, 2, 3));
    v11 = _mm_shuffle_ps(d0, v11, _MM_SHUFFLE(0, 2, 1, 2));

    v13 = _mm_shuffle_ps(d1, d2, _MM_SHUFFLE(2, 2, 1, 0));
    v02 = _mm_shuffle_ps(mt.r[3], mt.r[3], _MM_SHUFFLE(2, 1, 3, 2));
    v12 = _mm_shuffle_ps(d1, v13, _MM_SHUFFLE(2, 1, 0, 3));
    v03 = _mm_shuffle_ps(mt.r[2], mt.r[2], _MM_SHUFFLE(1, 3, 2, 3));
    v13 = _mm_shuffle_ps(d1, v13, _MM_SHUFFLE(0, 2, 1, 2));

    c0 = GVK_SIMD_FNMADD(v00, v10, c0);
    c2 = GVK_SIMD_FNMADD(v01, v11, c2);
    c4 = GVK_SIMD_FNMADD(v02, v12, c4);
    c6 = GVK_SIMD_FNMADD(v03, v13, c6);

    v00 = _mm_shuffle_ps(mt.r[1], mt.r[1], _MM_SHUFFLE(0, 3, 0, 3));
    v10 = _mm_shuffle_ps(d0, d2, _MM_SHUFFLE(1, 0, 2, 2));
    v10 = _mm_shuffle_ps(v10, v10, _MM_SHUFFLE(0, 2, 3, 0));
    v01 = _mm_shuffle_ps(mt.r[0], mt.r[0], _MM_SHUFFLE(2, 0, 3, 1));
    v11 = _mm_shuffle_ps(d0, d2, _MM_SHUFFLE(1, 0, 3, 0));
    v11 = _mm_shuffle_ps(v11, v11, _MM_SHUFFLE(2, 1, 0, 3));
    v02 = _mm_shuffle_ps(mt.r[3], mt.r[3], _MM_SHUFFLE(0, 3, 0, 3));
    v12 = _mm_shuffle_ps(d1, d2, _MM_SHUFFLE(3, 2, 2, 2));
    v12 = _mm_shuffle_ps(v12, v12, _MM_SHUFFLE(0, 2, 3, 0));
    v03 = _mm_shuffle_ps(mt.r[2], mt.r[2], _MM_SHUFFLE(2, 0, 3, 1));
    v13 = _mm_shuffle_ps(d1, d2, _MM_SHUFFLE(3, 2, 3, 0));
    v13 = _mm_shuffle_ps(v13, v13, _MM_SHUFFLE(2, 1, 0, 3));

    v00 = _mm_mul_ps(v00, v10);
    v01 = _mm_mul_ps(v01, v11);
    v02 = _mm_mul_ps(v02, v12);
    v03 = _mm_mul_ps(v03, v13);
    const Vec4 c1 = _mm_sub_ps(c0, v00);
    c0 = _mm_add_ps(c0, v00);
    const Vec4 c3 = _mm_add_ps(c2, v01);
    c2 = _mm_sub_ps(c2, v01);
    const Vec4 c5 = _mm_sub_ps(c4, v02);
    c4 = _mm_add_ps(c4, v02);
    const Vec4 c7 = _mm_add_ps(c6, v03);
    c6 = _mm_sub_ps(c6, v03);

    c0 = _mm_shuffle_ps(c0, c1, _MM_SHUFFLE(3, 1, 2, 0));
    c2 = _mm_shuffle_ps(c2, c3, _MM_SHUFFLE(3, 1, 2, 0));
    c4 = _mm_shuffle_ps(c4, c5, _MM_SHUFFLE(3, 1, 2, 0));
    c6 = _mm_shuffle_ps(c6, c7, _MM_SHUFFLE(3, 1, 2, 0));
    c0 = _mm_shuffle_ps(c0, c0, _MM_SHUFFLE(3, 1, 2, 0));
    c2 = _mm_shuffle_ps(c2, c2, _MM_SHUFFLE(3, 1, 2, 0));
    c4 = _mm_shuffle_ps(c4, c4, _MM_SHUFFLE(3, 1, 2, 0));
    c6 = _mm_shuffle_ps(c6, c6, _MM_SHUFFLE(3, 1, 2, 0));

    Vec4 det = Dot4(c0, mt.r[0]);
    if (determinant)
        *determinant = det;

    det = _mm_div_ps(detail::One(), det);
    Mat4 result;
    result.r[0] = _mm_mul_ps(c0, det);
    result.r[1] = _mm_mul_ps(c2, det);
    result.r[2] = _mm_mul_ps(c4, det);
    result.r[3] = _mm_mul_ps(c6, det);
    return result;
}

inline Mat4 GVK_SIMD_CALL Translation(float x, float y, float z) noexcept
{
    Mat4 m;
    m.r[0] = _mm_set_ps(0.0f, 0.0f, 0.0f, 1.0f);
    m.r[1] = _mm_set_ps(0.0f, 0.0f, 1.0f, 0.0f);
    m.r[2] = _mm_set_ps(0.0f, 1.0f, 0.0f, 0.0f);
    m.r[3] = _mm_set_ps(1.0f, z, y, x);
    return m;
}

inline Mat4 GVK_SIMD_CALL Scaling(float x, float y, float z) noexcept
{
    Mat4 m;
    m.r[0] = _mm_set_ps(0.0f, 0.0f, 0.0f, x);
    m.r[1] = _mm_set_ps(0.0f, 0.0f, y, 0.0f);
    m.r[2] = _mm_set_ps(0.0f, z, 0.0f, 0.0f);
    m.r[3] = _mm_set_ps(1.0f, 0.0f, 0.0f, 0.0f);
    return m;
}

// Orthographic projection for a left-handed view, depth from zero at the near plane to one at the far plane.
inline Mat4 GVK_SIMD_CALL OrthographicOffCenterLH(
    float viewLeft, float viewRight, float viewBottom, float viewTop, float nearZ, float farZ) noexcept
{
    const float reciprocalWidth = 1.0f / (viewRight - viewLeft);
    const float reciprocalHeight = 1.0f / (viewTop - viewBottom);
    const float range = 1.0f / (farZ - nearZ);

    const Vec4 values = _mm_set_ps(1.0f, range, reciprocalHeight, reciprocalWidth);
    const Vec4 offsets = _mm_set_ps(1.0f, -nearZ, -(viewTop + viewBottom), -(viewLeft + viewRight));

    Mat4 m;
    Vec4 t = _mm_setzero_ps();
    t = _mm_move_ss(t, values);
    t = _mm_add_ss(t, t);
    m.r[0] = t;

    t = _mm_and_ps(values, detail::MaskY());
    t = _mm_add_ps(t, t);
    m.r[1] = t;

    m.r[2] = _mm_and_ps(values, detail::MaskZ());
    m.r[3] = _mm_mul_ps(values, offsets);
    return m;
}

// Half precision floats, rounded to nearest even.
inline Half FloatToHalf(float value) noexcept
{
#if defined(GVK_SIMD_F16C)
    const __m128i h = _mm_cvtps_ph(_mm_set_ss(value), _MM_FROUND_TO_NEAREST_INT);
    return static_cast<Half>(_mm_extract_epi16(h, 0));
#else
    uint32_t result;
    uint32_t bits = static_cast<uint32_t>(_mm_cvtsi128_si32(_mm_castps_si128(_mm_set_ss(value))));
    const uint32_t sign = (bits & 0x80000000U) >> 16U;
    bits &= 0x7FFFFFFFU;
    if (bits >= 0x47800000)
    {
        // Too large for a half: infinity, or a NaN that keeps its top payload bits.
        result = 0x7C00U | ((bits > 0x7F800000) ? (0x200 | ((bits >> 13U) & 0x3FFU)) : 0U);
    }
    else if (bits <= 0x33000000U)
    {
        result = 0;
    }
    else if (bits < 0x38800000U)
    {
        // Too small for a normalized half.
        const uint32_t shift = 125U - (bits >> 23U);
        bits = 0x800000U | (bits & 0x7FFFFFU);
        result = bits >> (shift + 1);
        const uint32_t s = (bits & ((1U << shift) - 1)) != 0;
        result += (result | s) & ((bits >> shift) & 1U);
    }
    else
    {
        bits += 0xC8000000U;
        result = ((bits + 0x0FFFU + ((bits >> 13U) & 1U)) >> 13U) & 0x7FFFU;
    }
    return static_cast<Half>(result | sign);
#endif
}

// Four at once, each in the low half of its lane under copies of its sign, as _mm_packs_epi32 wants them.
inline __m128i FloatsToHalves(__m128 values) noexcept
{
#if defined(GVK_SIMD_F16C)
    const __m128i h = _mm_cvtps_ph(values, _MM_FROUND_TO_NEAREST_INT);
    return _mm_srai_epi32(_mm_unpacklo_epi16(h, h), 16);
#else
    const __m128i sign = _mm_and_si128(_mm_castps_si128(values), _mm_set1_epi32(static_cast<int>(0x80000000U)));
    const __m128i bits = _mm_xor_si128(_mm_castps_si128(values), sign);
    // Too small for a normalized half: added to a half the bits that are left are the half's, rounded by the addition.
    const __m128i shift = _mm_castps_si128(_mm_set1_ps(0.5f));
    const __m128i tiny = _mm_sub_epi32(_mm_castps_si128(_mm_add_ps(_mm_castsi128_ps(bits), _mm_castsi128_ps(shift))), shift);
    // The exponent takes the half's bias, and what is cut off rounds to the even one.
    const __m128i odd = _mm_and_si128(_mm_srli_epi32(bits, 13), _mm_set1_epi32(1));
    const __m128i rebased = _mm_add_epi32(bits, _mm_set1_epi32(static_cast<int>(0xC8000FFFU)));
    const __m128i normal = _mm_srli_epi32(_mm_add_epi32(rebased, odd), 13);
    // Too large: infinity, or a NaN that keeps its top payload bits.
    const __m128i payload = _mm_or_si128(_mm_and_si128(_mm_srli_epi32(bits, 13), _mm_set1_epi32(0x3FF)), _mm_set1_epi32(0x200));
    const __m128i nan = _mm_cmpgt_epi32(bits, _mm_set1_epi32(0x7F800000));
    const __m128i large = _mm_or_si128(_mm_set1_epi32(0x7C00), _mm_and_si128(nan, payload));

    const auto choose = [](__m128i yes, __m128i first, __m128i second) {
        return _mm_or_si128(_mm_and_si128(yes, first), _mm_andnot_si128(yes, second));
    };
    const __m128i finite = choose(_mm_cmplt_epi32(bits, _mm_set1_epi32(0x38800000)), tiny, normal);
    const __m128i halves = choose(_mm_cmplt_epi32(bits, _mm_set1_epi32(0x47800000)), finite, large);
    return _mm_or_si128(halves, _mm_srai_epi32(sign, 16));
#endif
}

inline Half* FloatToHalfStream(Half* out, size_t outStride, const float* in, size_t inStride, size_t count) noexcept
{
    auto src = reinterpret_cast<const uint8_t*>(in);
    auto dst = reinterpret_cast<uint8_t*>(out);
    for (size_t i = 0; i < count; ++i)
    {
        *reinterpret_cast<Half*>(dst) = FloatToHalf(*reinterpret_cast<const float*>(src));
        src += inStride;
        dst += outStride;
    }
    return out;
}
} // namespace gvk::simd

#undef GVK_SIMD_SPLAT
#undef GVK_SIMD_FMADD
#undef GVK_SIMD_FNMADD
