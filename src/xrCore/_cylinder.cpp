#include "stdafx.h"

#include "xrCore/_cylinder.h"
#include "xrCommon/math_funcs_inline.h"

#include <algorithm>
#include <limits>

// A line is in the cylinder where it is both between the caps and in the wall that goes on for ever: from the later of the two
// places where it comes in to the earlier of the two where it goes out.
Fcylinder::ERP_Result Fcylinder::intersect(const Fvector3& start, const Fvector3& dir, float& dist) const
{
    Fvector3 u, v;
    Fvector3::generate_orthonormal_basis(m_direction, u, v);
    Fvector3 way = {u.dotproduct(dir), v.dotproduct(dir), m_direction.dotproduct(dir)};
    const float scale = 1.f / way.normalize_magn();
    const Fvector3 off = Fvector3().sub(start, m_center);
    Fvector3 from = {u.dotproduct(off), v.dotproduct(off), m_direction.dotproduct(off)};
    // Counted from where the line passes the centre: from a hundred metres away the squares would leave centimetres to rounding.
    const float middle = -from.dotproduct(way);
    from.mad(way, middle);
    const float half = 0.5f * m_height;
    const float aside = from.x * from.x + from.y * from.y - m_radius * m_radius;

    float in = -std::numeric_limits<float>::max(), out = std::numeric_limits<float>::max();
    if (_abs(way.z) > 1e-12f)
    {
        const float turn = 1.f / way.z, top = (half - from.z) * turn, bottom = (-half - from.z) * turn;
        in = std::min(top, bottom);
        out = std::max(top, bottom);
    }
    else if (_abs(from.z) > half)
        return rpNone;

    if (_abs(way.z) < 1.f)
    {
        const float a = way.x * way.x + way.y * way.y, b = from.x * way.x + from.y * way.y;
        const float square = b * b - a * aside;
        if (square < 0.f)
            return rpNone;
        const float root = _sqrt(square), turn = 1.f / a;
        in = std::max(in, (-b - root) * turn);
        out = std::min(out, (-b + root) * turn);
    }
    else if (aside > 0.f)
        return rpNone;

    if (in > out)
        return rpNone;
    in = (in + middle) * scale;
    out = (out + middle) * scale;
    const float met = in < 0.f ? out : in;
    if (met < 0.f || !(met < dist))
        return rpNone;
    dist = met;
    return in < 0.f ? rpOriginInside : rpOriginOutside;
}
