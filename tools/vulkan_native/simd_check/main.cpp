// Copyright (c) 2026 Grizzly
// Released under the MIT licence, see License.txt
//
// Compares every function of gvk_simd.h with DirectXMath, bit for bit, over random inputs with special values.
// A lane that is a NaN on both sides counts as equal: which NaN comes out of an operation with two of them is left to
// the compiler (the order of the operands of a commutative instruction, the form of a negation).
//   simd_check [--n <inputs per function>] [--seed <n>] [--exhaustive]
#include <DirectXMath.h>
#include <DirectXPackedVector.h>

#include "gvk_simd.h"

#include <cmath>
#include <cstdint>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <string>
#include <vector>

namespace dx = DirectX;
namespace gs = gvk::simd;

namespace
{
struct Rng
{
    uint64_t s;
    uint64_t next()
    {
        s += 0x9E3779B97F4A7C15ull;
        uint64_t z = s;
        z = (z ^ (z >> 30)) * 0xBF58476D1CE4E5B9ull;
        z = (z ^ (z >> 27)) * 0x94D049BB133111EBull;
        return z ^ (z >> 31);
    }
    uint32_t u32() { return static_cast<uint32_t>(next() >> 32); }
    float unit() { return static_cast<float>(u32() >> 8) * (1.0f / 16777216.0f); }
    float range(float lo, float hi) { return lo + (hi - lo) * unit(); }
};

float FromBits(uint32_t b)
{
    float f;
    std::memcpy(&f, &b, 4);
    return f;
}

uint32_t ToBits(float f)
{
    uint32_t b;
    std::memcpy(&b, &f, 4);
    return b;
}

constexpr uint32_t kSpecials[] = {
    0x00000000, 0x80000000, 0x3F800000, 0xBF800000, 0x7F800000, 0xFF800000, 0x7FC00000, 0xFFC00000, 0x7FA00000,
    0x7FC12345, 0x00000001, 0x007FFFFF, 0x00800000, 0x80000001, 0x7F7FFFFF, 0xFF7FFFFF, 0x33000000, 0x47800000,
    0x38800000, 0x3F000000, 0x40000000, 0x358637BD, 0x7E967699,
};

// A float of the sort a renderer meets, and every sort that breaks a renderer.
float RandFloat(Rng& g, uint32_t specialPerThousand = 40)
{
    const uint32_t k = g.u32() % 1000;
    if (k < specialPerThousand)
        return FromBits(kSpecials[g.u32() % std::size(kSpecials)]);
    if (k < specialPerThousand + 30)
        return FromBits(g.u32());
    if (k < specialPerThousand + 130)
    {
        const float m = g.range(1.0f, 2.0f) * (g.u32() & 1 ? 1.0f : -1.0f);
        return std::ldexp(m, static_cast<int>(g.u32() % 121) - 60);
    }
    return g.range(-100.0f, 100.0f);
}

gs::Vec4 RandVec(Rng& g)
{
    const uint32_t mode = g.u32() % 64;
    if (mode == 0)
        return _mm_setzero_ps();
    if (mode == 1)
        return _mm_set_ps(RandFloat(g), 0.0f, 0.0f, 0.0f);
    if (mode < 8)
        return _mm_set_ps(g.range(-10, 10), g.range(-10, 10), g.range(-10, 10), g.range(-10, 10));
    return _mm_set_ps(RandFloat(g), RandFloat(g), RandFloat(g), RandFloat(g));
}

gs::Mat4 RandMat(Rng& g)
{
    gs::Mat4 m;
    const uint32_t mode = g.u32() % 20;
    for (int i = 0; i < 4; ++i)
    {
        if (mode < 10)
            m.r[i] = _mm_set_ps(g.range(-10, 10), g.range(-10, 10), g.range(-10, 10), g.range(-10, 10));
        else if (mode < 15)
            m.r[i] = _mm_set_ps(i == 3 ? 1.0f : 0.0f, g.range(-5, 5), g.range(-5, 5), g.range(-5, 5));
        else
            m.r[i] = RandVec(g);
    }
    if (mode == 15)
        m.r[1] = m.r[2];
    else if (mode == 16)
        m.r[3] = _mm_setzero_ps();
    else if (mode == 17)
    {
        m.r[0] = _mm_set_ps(0, 0, 0, 1);
        m.r[1] = _mm_set_ps(0, 0, 1, 0);
        m.r[2] = _mm_set_ps(0, 1, 0, 0);
        m.r[3] = _mm_set_ps(1, RandFloat(g), RandFloat(g), RandFloat(g));
    }
    return m;
}

dx::XMMATRIX ToDx(const gs::Mat4& m) { return dx::XMMATRIX(m.r[0], m.r[1], m.r[2], m.r[3]); }

// Set when a comparison found a difference that is more than the payload or the sign of a NaN.
bool g_realDifference = false;

bool Same(__m128 a, __m128 b)
{
    if (_mm_movemask_epi8(_mm_cmpeq_epi32(_mm_castps_si128(a), _mm_castps_si128(b))) == 0xFFFF)
        return true;
    // Lanes that differ and are not NaN on both sides are a real difference.
    const int equal = _mm_movemask_ps(_mm_castsi128_ps(_mm_cmpeq_epi32(_mm_castps_si128(a), _mm_castps_si128(b))));
    const int bothNan = _mm_movemask_ps(_mm_and_ps(_mm_cmpunord_ps(a, a), _mm_cmpunord_ps(b, b)));
    if ((equal | bothNan) != 0xF)
        g_realDifference = true;
    return false;
}
bool Same(float a, float b)
{
    if (ToBits(a) == ToBits(b))
        return true;
    if (!(std::isnan(a) && std::isnan(b)))
        g_realDifference = true;
    return false;
}
bool Same(const dx::XMMATRIX& a, const gs::Mat4& b)
{
    return Same(a.r[0], b.r[0]) && Same(a.r[1], b.r[1]) && Same(a.r[2], b.r[2]) && Same(a.r[3], b.r[3]);
}

struct Tally
{
    std::string name;
    uint64_t runs = 0;
    uint64_t failures = 0;
    // Failures that differ in the payload or the sign of a NaN alone.
    uint64_t nanOnly = 0;
};

std::vector<Tally> g_tallies;
uint64_t g_count = 1000000;
Rng g_rng{1};

template <typename Fn>
void Test(const char* name, Fn&& fn)
{
    Tally t;
    t.name = name;
    for (uint64_t i = 0; i < g_count; ++i)
    {
        ++t.runs;
        g_realDifference = false;
        if (!fn(g_rng))
        {
            ++t.failures;
            if (!g_realDifference)
                ++t.nanOnly;
            else if (t.failures - t.nanOnly <= 2)
                std::printf("  real mismatch in %s at input %llu\n", name, static_cast<unsigned long long>(i));
        }
    }
    g_tallies.push_back(t);
}

void CheckLayout()
{
    static_assert(sizeof(gs::Float2) == sizeof(dx::XMFLOAT2) && sizeof(gs::Float3) == sizeof(dx::XMFLOAT3));
    static_assert(sizeof(gs::Float4) == sizeof(dx::XMFLOAT4) && sizeof(gs::Float4x4) == sizeof(dx::XMFLOAT4X4));
    static_assert(sizeof(gs::Mat4) == sizeof(dx::XMMATRIX) && alignof(gs::Mat4) == alignof(dx::XMMATRIX));
    static_assert(sizeof(gs::Half) == sizeof(dx::PackedVector::HALF));
    static_assert(offsetof(gs::Float4x4, _44) == offsetof(dx::XMFLOAT4X4, _44));
    static_assert(offsetof(gs::Float4x4, _21) == offsetof(dx::XMFLOAT4X4, _21));
    static_assert(offsetof(gs::Float4, w) == offsetof(dx::XMFLOAT4, w));
    static_assert(offsetof(gs::Float3, z) == offsetof(dx::XMFLOAT3, z));
}

// A stream of points: counts that reach the four-wide loop and its remainder, strides, alignments, in place.
bool StreamCase(Rng& g)
{
    const size_t count = g.u32() % 38;
    static const size_t inStrides[] = {12, 12, 16, 20, 24};
    static const size_t outStrides[] = {12, 12, 16, 20};
    const size_t inStride = inStrides[g.u32() % std::size(inStrides)];
    size_t outStride = outStrides[g.u32() % std::size(outStrides)];
    const bool inPlace = (g.u32() % 4) == 0;
    if (inPlace)
        outStride = inStride;
    const size_t inOffset = (g.u32() % 3) * 4;
    const size_t outOffset = (g.u32() % 3) * 4;
    const gs::Mat4 m = RandMat(g);

    alignas(16) uint8_t src[1024];
    alignas(16) uint8_t a[1024];
    alignas(16) uint8_t b[1024];
    for (auto& v : src)
        v = static_cast<uint8_t>(g.u32());
    for (size_t i = 0; i < count; ++i)
    {
        float* f = reinterpret_cast<float*>(src + inOffset + i * inStride);
        f[0] = RandFloat(g, 10);
        f[1] = RandFloat(g, 10);
        f[2] = RandFloat(g, 10);
    }
    std::memcpy(a, src, sizeof(a));
    std::memcpy(b, src, sizeof(b));

    const auto in = reinterpret_cast<const gs::Float3*>(src + inOffset);
    gs::Float3* outB = reinterpret_cast<gs::Float3*>(b + (inPlace ? inOffset : outOffset));
    dx::XMFLOAT3* outA = reinterpret_cast<dx::XMFLOAT3*>(a + (inPlace ? inOffset : outOffset));
    const dx::XMFLOAT3* inA = inPlace ? outA : reinterpret_cast<const dx::XMFLOAT3*>(src + inOffset);
    const gs::Float3* inB = inPlace ? outB : in;
    if (count == 0)
        return true;
    dx::XMVector3TransformCoordStream(outA, outStride, inA, inStride, count, ToDx(m));
    gs::TransformCoordStream3(outB, outStride, inB, inStride, count, m);
    return std::memcmp(a, b, sizeof(a)) == 0;
}

int Run()
{
    CheckLayout();

    Test("Set", [](Rng& g) {
        const float x = RandFloat(g), y = RandFloat(g), z = RandFloat(g), w = RandFloat(g);
        return Same(dx::XMVectorSet(x, y, z, w), gs::Set(x, y, z, w));
    });
    Test("GetX", [](Rng& g) { const auto v = RandVec(g); return Same(dx::XMVectorGetX(v), gs::GetX(v)); });
    Test("GetW", [](Rng& g) { const auto v = RandVec(g); return Same(dx::XMVectorGetW(v), gs::GetW(v)); });
    Test("SetW", [](Rng& g) { const auto v = RandVec(g); const float w = RandFloat(g); return Same(dx::XMVectorSetW(v, w), gs::SetW(v, w)); });
    Test("SplatW", [](Rng& g) { const auto v = RandVec(g); return Same(dx::XMVectorSplatW(v), gs::SplatW(v)); });
    Test("Negate", [](Rng& g) { const auto v = RandVec(g); return Same(dx::XMVectorNegate(v), gs::Negate(v)); });
    Test("Add", [](Rng& g) { const auto a = RandVec(g), b = RandVec(g); return Same(dx::XMVectorAdd(a, b), gs::Add(a, b)); });
    Test("Sub", [](Rng& g) { const auto a = RandVec(g), b = RandVec(g); return Same(dx::XMVectorSubtract(a, b), gs::Sub(a, b)); });
    Test("Mul", [](Rng& g) { const auto a = RandVec(g), b = RandVec(g); return Same(dx::XMVectorMultiply(a, b), gs::Mul(a, b)); });
    Test("Div", [](Rng& g) { const auto a = RandVec(g), b = RandVec(g); return Same(dx::XMVectorDivide(a, b), gs::Div(a, b)); });
    Test("Scale", [](Rng& g) { const auto a = RandVec(g); const float s = RandFloat(g); return Same(dx::XMVectorScale(a, s), gs::Scale(a, s)); });

    Test("operator+ - (unary)", [](Rng& g) {
        const auto a = RandVec(g);
        return Same(dx::operator+(a), gs::operator+(a)) && Same(dx::operator-(a), gs::operator-(a));
    });
    Test("operator+ - * / (vector, vector)", [](Rng& g) {
        const auto a = RandVec(g), b = RandVec(g);
        return Same(dx::operator+(a, b), gs::operator+(a, b)) && Same(dx::operator-(a, b), gs::operator-(a, b)) &&
            Same(dx::operator*(a, b), gs::operator*(a, b)) && Same(dx::operator/(a, b), gs::operator/(a, b));
    });
    Test("operator* / (vector, float), * (float, vector)", [](Rng& g) {
        const auto a = RandVec(g);
        const float s = RandFloat(g);
        return Same(dx::operator*(a, s), gs::operator*(a, s)) && Same(dx::operator*(s, a), gs::operator*(s, a)) &&
            Same(dx::operator/(a, s), gs::operator/(a, s));
    });
    Test("operator+= -= *= /= (vector, vector and float)", [](Rng& g) {
        const auto a = RandVec(g), b = RandVec(g);
        const float s = RandFloat(g);
        auto x1 = a, y1 = a;
        dx::operator+=(x1, b);
        gs::operator+=(y1, b);
        bool ok = Same(x1, y1);
        x1 = a, y1 = a;
        dx::operator-=(x1, b);
        gs::operator-=(y1, b);
        ok = ok && Same(x1, y1);
        x1 = a, y1 = a;
        dx::operator*=(x1, b);
        gs::operator*=(y1, b);
        ok = ok && Same(x1, y1);
        x1 = a, y1 = a;
        dx::operator/=(x1, b);
        gs::operator/=(y1, b);
        ok = ok && Same(x1, y1);
        x1 = a, y1 = a;
        dx::operator*=(x1, s);
        gs::operator*=(y1, s);
        ok = ok && Same(x1, y1);
        x1 = a, y1 = a;
        dx::operator/=(x1, s);
        gs::operator/=(y1, s);
        return ok && Same(x1, y1);
    });

    Test("Dot3", [](Rng& g) { const auto a = RandVec(g), b = RandVec(g); return Same(dx::XMVector3Dot(a, b), gs::Dot3(a, b)); });
    Test("Dot4", [](Rng& g) { const auto a = RandVec(g), b = RandVec(g); return Same(dx::XMVector4Dot(a, b), gs::Dot4(a, b)); });
    Test("Length3", [](Rng& g) { const auto a = RandVec(g); return Same(dx::XMVector3Length(a), gs::Length3(a)); });
    Test("Length2", [](Rng& g) { const auto a = RandVec(g); return Same(dx::XMVector2Length(a), gs::Length2(a)); });
    Test("Normalize3", [](Rng& g) { const auto a = RandVec(g); return Same(dx::XMVector3Normalize(a), gs::Normalize3(a)); });
    Test("Cross3", [](Rng& g) { const auto a = RandVec(g), b = RandVec(g); return Same(dx::XMVector3Cross(a, b), gs::Cross3(a, b)); });
    Test("PlaneDotCoord", [](Rng& g) { const auto a = RandVec(g), b = RandVec(g); return Same(dx::XMPlaneDotCoord(a, b), gs::PlaneDotCoord(a, b)); });
    Test("PlaneDotNormal", [](Rng& g) { const auto a = RandVec(g), b = RandVec(g); return Same(dx::XMPlaneDotNormal(a, b), gs::PlaneDotNormal(a, b)); });

    Test("Transform3", [](Rng& g) { const auto v = RandVec(g); const auto m = RandMat(g); return Same(dx::XMVector3Transform(v, ToDx(m)), gs::Transform3(v, m)); });
    Test("TransformNormal3", [](Rng& g) { const auto v = RandVec(g); const auto m = RandMat(g); return Same(dx::XMVector3TransformNormal(v, ToDx(m)), gs::TransformNormal3(v, m)); });
    Test("TransformCoordStream3", StreamCase);

    Test("Mul (matrix, matrix)", [](Rng& g) { const auto a = RandMat(g), b = RandMat(g); return Same(dx::XMMatrixMultiply(ToDx(a), ToDx(b)), gs::Mul(a, b)); });
    Test("Mat4::operator* and *=", [](Rng& g) {
        const auto a = RandMat(g), b = RandMat(g);
        auto c = a;
        c *= b;
        auto d = ToDx(a);
        d *= ToDx(b);
        return Same(ToDx(a) * ToDx(b), a * b) && Same(d, c);
    });
    Test("Transpose", [](Rng& g) { const auto a = RandMat(g); return Same(dx::XMMatrixTranspose(ToDx(a)), gs::Transpose(a)); });
    Test("Inverse", [](Rng& g) {
        const auto a = RandMat(g);
        dx::XMVECTOR detA;
        gs::Vec4 detB;
        const auto ra = dx::XMMatrixInverse(&detA, ToDx(a));
        const auto rb = gs::Inverse(&detB, a);
        return Same(ra, rb) && Same(detA, detB) && Same(dx::XMMatrixInverse(nullptr, ToDx(a)), gs::Inverse(nullptr, a));
    });
    Test("Translation", [](Rng& g) { const float x = RandFloat(g), y = RandFloat(g), z = RandFloat(g); return Same(dx::XMMatrixTranslation(x, y, z), gs::Translation(x, y, z)); });
    Test("Scaling", [](Rng& g) { const float x = RandFloat(g), y = RandFloat(g), z = RandFloat(g); return Same(dx::XMMatrixScaling(x, y, z), gs::Scaling(x, y, z)); });
    Test("OrthographicOffCenterLH", [](Rng& g) {
        const float l = RandFloat(g), r = RandFloat(g), b = RandFloat(g), t = RandFloat(g), n = RandFloat(g), f = RandFloat(g);
        return Same(dx::XMMatrixOrthographicOffCenterLH(l, r, b, t, n, f), gs::OrthographicOffCenterLH(l, r, b, t, n, f));
    });
    Test("Mat4 (sixteen floats, pointer)", [](Rng& g) {
        alignas(16) float f[16];
        for (auto& v : f)
            v = RandFloat(g);
        const dx::XMMATRIX a(f[0], f[1], f[2], f[3], f[4], f[5], f[6], f[7], f[8], f[9], f[10], f[11], f[12], f[13], f[14], f[15]);
        const gs::Mat4 b(f[0], f[1], f[2], f[3], f[4], f[5], f[6], f[7], f[8], f[9], f[10], f[11], f[12], f[13], f[14], f[15]);
        return Same(a, b) && Same(dx::XMMATRIX(f), gs::Mat4(f));
    });

    Test("LoadFloat2 3 4 and StoreFloat3 4", [](Rng& g) {
        alignas(16) float f[8];
        for (auto& v : f)
            v = RandFloat(g);
        const auto v = RandVec(g);
        bool ok = Same(dx::XMLoadFloat2(reinterpret_cast<const dx::XMFLOAT2*>(f + 1)), gs::LoadFloat2(reinterpret_cast<const gs::Float2*>(f + 1)));
        ok = ok && Same(dx::XMLoadFloat3(reinterpret_cast<const dx::XMFLOAT3*>(f + 1)), gs::LoadFloat3(reinterpret_cast<const gs::Float3*>(f + 1)));
        ok = ok && Same(dx::XMLoadFloat4(reinterpret_cast<const dx::XMFLOAT4*>(f + 1)), gs::LoadFloat4(reinterpret_cast<const gs::Float4*>(f + 1)));
        float a[8] = {}, b[8] = {};
        dx::XMStoreFloat3(reinterpret_cast<dx::XMFLOAT3*>(a), v);
        gs::StoreFloat3(reinterpret_cast<gs::Float3*>(b), v);
        ok = ok && std::memcmp(a, b, sizeof(a)) == 0;
        dx::XMStoreFloat4(reinterpret_cast<dx::XMFLOAT4*>(a + 2), v);
        gs::StoreFloat4(reinterpret_cast<gs::Float4*>(b + 2), v);
        return ok && std::memcmp(a, b, sizeof(a)) == 0;
    });
    Test("LoadFloat4x4 and StoreFloat4x4", [](Rng& g) {
        float f[17];
        for (auto& v : f)
            v = RandFloat(g);
        const auto m = RandMat(g);
        bool ok = Same(dx::XMLoadFloat4x4(reinterpret_cast<const dx::XMFLOAT4X4*>(f + 1)), gs::LoadFloat4x4(reinterpret_cast<const gs::Float4x4*>(f + 1)));
        float a[17] = {}, b[17] = {};
        dx::XMStoreFloat4x4(reinterpret_cast<dx::XMFLOAT4X4*>(a + 1), ToDx(m));
        gs::StoreFloat4x4(reinterpret_cast<gs::Float4x4*>(b + 1), m);
        return ok && std::memcmp(a, b, sizeof(a)) == 0;
    });

    Test("FloatToHalf", [](Rng& g) {
        const float v = RandFloat(g, 100);
        return dx::PackedVector::XMConvertFloatToHalf(v) == gs::FloatToHalf(v);
    });
    Test("FloatToHalfStream", [](Rng& g) {
        float in[40];
        const size_t count = g.u32() % 40;
        for (auto& v : in)
            v = RandFloat(g, 100);
        uint16_t a[80] = {}, b[80] = {};
        const size_t outStride = (g.u32() & 1) ? 2 : 4;
        dx::PackedVector::XMConvertFloatToHalfStream(a, outStride, in, 4, count);
        gs::FloatToHalfStream(b, outStride, in, 4, count);
        return std::memcmp(a, b, sizeof(a)) == 0;
    });
    return 0;
}

// Every one of the 2^32 floats through both converters.
bool ExhaustiveHalf()
{
    uint64_t bad = 0;
    for (uint64_t i = 0; i <= 0xFFFFFFFFull; ++i)
    {
        const float v = FromBits(static_cast<uint32_t>(i));
        if (dx::PackedVector::XMConvertFloatToHalf(v) != gs::FloatToHalf(v) && ++bad <= 3)
            std::printf("  half mismatch at bits %08llx\n", static_cast<unsigned long long>(i));
    }
    std::printf("%-52s %12llu  %s\n", "FloatToHalf (every float)", 0xFFFFFFFFull + 1, bad ? "FAIL" : "ok");
    return bad == 0;
}
} // namespace

int main(int argc, char** argv)
{
    bool exhaustive = false;
    for (int i = 1; i < argc; ++i)
    {
        if (!std::strcmp(argv[i], "--n") && i + 1 < argc)
            g_count = std::strtoull(argv[++i], nullptr, 10);
        else if (!std::strcmp(argv[i], "--seed") && i + 1 < argc)
            g_rng.s = std::strtoull(argv[++i], nullptr, 10);
        else if (!std::strcmp(argv[i], "--exhaustive"))
            exhaustive = true;
    }

#if defined(__AVX2__)
    std::printf("build: AVX2 (fused multiply-add, SSE4.1, F16C)\n");
#elif defined(__AVX__)
    std::printf("build: AVX (SSE4.1)\n");
#else
    std::printf("build: SSE2 baseline\n");
#endif
    std::printf("DirectXMath %d, %llu inputs per function\n", DIRECTX_MATH_VERSION, static_cast<unsigned long long>(g_count));

    Run();
    bool ok = true;
    for (const auto& t : g_tallies)
    {
        const uint64_t real = t.failures - t.nanOnly;
        std::printf("%-52s %12llu  %s", t.name.c_str(), static_cast<unsigned long long>(t.runs), real ? "FAIL" : "ok");
        if (t.nanOnly)
            std::printf(" (%llu inputs differ in the payload or sign of a NaN only)", static_cast<unsigned long long>(t.nanOnly));
        std::printf("\n");
        ok = ok && real == 0;
    }
    if (exhaustive)
        ok = ExhaustiveHalf() && ok;
    std::printf("%zu checks, %s\n", g_tallies.size() + (exhaustive ? 1 : 0), ok ? "no difference but NaN payloads and signs" : "FAILED");
    return ok ? 0 : 1;
}
