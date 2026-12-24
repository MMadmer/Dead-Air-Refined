#include "stdafx.h"

#include "xrCore/_vector3d.h"

bool exact_normalize(float* a)
{
    double sqr_magnitude = a[0] * a[0] + a[1] * a[1] + a[2] * a[2];
    double epsilon = 1.192092896e-05F;
    if (sqr_magnitude > epsilon)
    {
        const double l = rsqrt(sqr_magnitude);
        for (int i = 0; i < 3; ++i)
            a[i] = float(a[i] * l);
        return true;
    }

    // One too short for its square is measured by its longest side.
    const double size[] = { _abs(double(a[0])), _abs(double(a[1])), _abs(double(a[2])) };
    const int longest = size[1] > size[0] ? (size[2] > size[1] ? 2 : 1) : (size[2] > size[0] ? 2 : 0);
    if (size[longest] <= 0.)
    {
        a[0] = a[2] = 0.f;
        a[1] = 1.f;
        return false;
    }
    const int one = longest == 0 ? 1 : 0, other = longest == 2 ? 1 : 2;
    const double u = a[one] / size[longest], v = a[other] / size[longest];
    const double length = rsqrt(u * u + v * v + 1);
    a[one] = float(u * length);
    a[other] = float(v * length);
    a[longest] = float(std::copysign(length, double(a[longest])));
    return true;
}

bool exact_normalize(Fvector3& a) { return exact_normalize(&a.x); }
