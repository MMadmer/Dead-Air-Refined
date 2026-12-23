#include "stdafx.h"

#include "noise.h"

#include <xmmintrin.h>

ICF int iFloor_SSE(float const x) { return _mm_cvtt_ss2si(_mm_set_ss(x)); }

//==============================================================================
// Perlin's noise from Texturing and Modeling...
#define B 256

#define DOT(a, b) (a[0] * b[0] + a[1] * b[1] + a[2] * b[2])
#define AT(rx, ry, rz) (rx * q[0] + ry * q[1] + rz * q[2]);
#define S_CURVE(t) (t * t * (3.f - 2.f * t))
#define LERP(t, a, b) (a + t * (b - a))

#define PN_SETUP(i, b0, b1, r0, r1) \
    t = vec[i] + 10000.f;           \
    tt = iFloor_SSE(t);             \
    b0 = tt & (B - 1);              \
    b1 = (b0 + 1) & (B - 1);        \
    r0 = t - float(tt);             \
    r1 = r0 - 1.f;

namespace
{
struct NoiseTables
{
    int p[B + B + 2]{};
    float g[B + B + 2][3]{};

    NoiseTables()
    {
        LegacyRandom random(1);
        for (int i = 0; i < B; ++i)
        {
            float v[3], s;
            do
            {
                for (float& axis : v)
                    axis = float((random.next() % (B + B)) - B) / B;
                s = DOT(v, v);
            }
            while (s > 1.0);
            s = _sqrt(s);
            for (int j = 0; j < 3; ++j)
                g[i][j] = v[j] / s;
            p[i] = i;
        }

        // (Begins one past the last: what stands there is part of the released pattern.)
        for (int i = B; i > 0; i -= 2)
            std::swap(p[i], p[random.next() % B]);

        for (int i = 0; i < B + 2; ++i)
        {
            p[B + i] = p[i];
            for (int j = 0; j < 3; ++j)
                g[B + i][j] = g[i][j];
        }
    }
};

const NoiseTables s_tables;
} // namespace

float noise3(const Fvector& vec)
{
    int bx0, bx1;
    int by0, by1;
    int bz0, bz1;
    int b00, b10, b01, b11;
    float rx0, rx1;
    float ry0, ry1;
    float rz0, rz1;
    const float* q;
    const auto& [p, g] = s_tables;
    float sx, sy, sz;
    float a, b, c, d, t, u, v;
    int i, j, tt;

    PN_SETUP(0, bx0, bx1, rx0, rx1);
    PN_SETUP(1, by0, by1, ry0, ry1);
    PN_SETUP(2, bz0, bz1, rz0, rz1);

    i = p[bx0];
    j = p[bx1];

    b00 = p[i + by0];
    b10 = p[j + by0];
    b01 = p[i + by1];
    b11 = p[j + by1];

    sx = S_CURVE(rx0);
    sy = S_CURVE(ry0);
    sz = S_CURVE(rz0);

    q = g[b00 + bz0];
    u = AT(rx0, ry0, rz0);
    q = g[b10 + bz0];
    v = AT(rx1, ry0, rz0);
    a = LERP(sx, u, v);

    q = g[b01 + bz0];
    u = AT(rx0, ry1, rz0);
    q = g[b11 + bz0];
    v = AT(rx1, ry1, rz0);
    b = LERP(sx, u, v);

    c = LERP(sy, a, b);

    q = g[b00 + bz1];
    u = AT(rx0, ry0, rz1);
    q = g[b10 + bz1];
    v = AT(rx1, ry0, rz1);
    a = LERP(sx, u, v);

    q = g[b01 + bz1];
    u = AT(rx0, ry1, rz1);
    q = g[b11 + bz1];
    v = AT(rx1, ry1, rz1);
    b = LERP(sx, u, v);

    d = LERP(sy, a, b);

    return 1.5f * LERP(sz, c, d);
}

//--------------------------------------------------------------------
float fractalsum3(const Fvector& v, float freq, int octaves)
{

    int i;
    float sum = 0.0;
    Fvector v_;
    float boost = freq;
    v_[0] = v[0] * freq;
    v_[1] = v[1] * freq;
    v_[2] = v[2] * freq;

    for (i = 0; i < octaves; i++)
    {
        sum += noise3(v_) / freq;
        freq *= 2.059f;
        v_[0] = v[0] * freq;
        v_[1] = v[1] * freq;
        v_[2] = v[2] * freq;
    }
    return sum * boost;
}

//--------------------------------------------------------------------
float turbulence3(const Fvector& v, float freq, int octaves)
{

    int i;
    float sum = 0.0;
    Fvector v_;
    float boost = freq;
    v_[0] = v[0] * freq;
    v_[1] = v[1] * freq;
    v_[2] = v[2] * freq;

    for (i = 0; i < octaves; i++)
    {
        sum += _abs(noise3(v_)) / freq;
        freq *= 2.059f;
        v_[0] = v[0] * freq;
        v_[1] = v[1] * freq;
        v_[2] = v[2] * freq;
    }
    return sum * boost;
}

#undef B
#undef DOT
#undef AT
#undef S_CURVE
#undef LERP
#undef PN_SETUP
