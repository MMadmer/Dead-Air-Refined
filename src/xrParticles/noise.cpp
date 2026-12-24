#include "xrCore/xrCore.h"

#include "noise.h"

namespace particles
{
// Perlin's noise from Texturing and Modeling...
Noise::Noise()
{
    LegacyRandom random;
    for (int i = 0; i < size; ++i)
    {
        float v[3], s;
        do
        {
            for (float& c : v)
                c = float(random.next() % (size + size) - size) / size;
            s = v[0] * v[0] + v[1] * v[1] + v[2] * v[2];
        } while (s > 1.f);
        s = _sqrt(s);
        for (int j = 0; j < 3; ++j)
            m_gradient[i][j] = v[j] / s;
    }

    for (int i = 0; i < size; ++i)
        m_order[i] = i;
    for (int i = size; i > 0; i -= 2)
        std::swap(m_order[i], m_order[random.next() % size]);

    for (int i = 0; i < size + 2; ++i)
    {
        m_order[size + i] = m_order[i];
        for (int j = 0; j < 3; ++j)
            m_gradient[size + i][j] = m_gradient[i][j];
    }
}

const Noise& Noise::shared()
{
    static const Noise noise;
    return noise;
}

float Noise::at(const Fvector& point) const
{
    int cell[3][2];
    float r[3][2], s[3];
    for (int i = 0; i < 3; ++i)
    {
        const float t = point[i] + 10000.f;
        const int whole = int(t);
        cell[i][0] = whole & (size - 1);
        cell[i][1] = (cell[i][0] + 1) & (size - 1);
        r[i][0] = t - float(whole);
        r[i][1] = r[i][0] - 1.f;
        s[i] = r[i][0] * r[i][0] * (3.f - 2.f * r[i][0]);
    }

    const int from[2] = {m_order[cell[0][0]], m_order[cell[0][1]]};
    const auto corner = [&](int x, int y, int z) {
        const float* g = m_gradient[m_order[from[x] + cell[1][y]] + cell[2][z]];
        return r[0][x] * g[0] + r[1][y] * g[1] + r[2][z] * g[2];
    };
    const auto lerp = [](float t, float a, float b) { return a + t * (b - a); };
    const auto along_x = [&](int y, int z) { return lerp(s[0], corner(0, y, z), corner(1, y, z)); };
    const auto along_y = [&](int z) { return lerp(s[1], along_x(0, z), along_x(1, z)); };
    return 1.5f * lerp(s[2], along_y(0), along_y(1));
}

float Noise::fractal_sum(const Fvector& point, float frequency, int octaves) const
{
    // An octave of the thirtieth power of two is finer than a number can tell: the count is an effect's word.
    constexpr int most_octaves = 32;
    octaves = std::min(octaves, most_octaves);
    float sum = 0.f;
    const float boost = frequency;
    for (int i = 0; i < octaves; ++i)
    {
        sum += at({point.x * frequency, point.y * frequency, point.z * frequency}) / frequency;
        frequency *= 2.059f;
    }
    return sum * boost;
}
} // namespace particles
