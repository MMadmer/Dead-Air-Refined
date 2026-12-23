#pragma once

#include "xrCore/xrCore.h"

namespace particles
{
// Perlin's gradient noise. Its tables are the same in every run: effects are authored against them.
class Noise
{
    static constexpr int size = 256;

    int m_order[size + size + 2]{};
    float m_gradient[size + size + 2][3]{};

    Noise();
    float at(const Fvector& point) const;

public:
    static const Noise& shared();

    float fractal_sum(const Fvector& point, float frequency, int octaves) const;
};
} // namespace particles
