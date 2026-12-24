#include "StdAfx.h"
#include "magic_box3.h"
#include "magic_minimize_nd.h"
#include "xrCore/Memory/Scratch.h"

#include <algorithm>
#include <xmmintrin.h>

namespace
{
// The points four abreast; the last one fills the last four up.
struct BoxPoints
{
    struct Four
    {
        __m128 x, y, z;
    };
    ScratchVector<Four> fours;

    BoxPoints(const ScratchScope& scratch, int count, const Fvector* points) : fours(scratch, size_t(count + 3) / 4)
    {
        for (int i = 0; i < count; i += 4)
        {
            const Fvector& p0 = points[i];
            const Fvector& p1 = points[std::min(i + 1, count - 1)];
            const Fvector& p2 = points[std::min(i + 2, count - 1)];
            const Fvector& p3 = points[std::min(i + 3, count - 1)];
            fours.push_back({_mm_setr_ps(p0.x, p1.x, p2.x, p3.x), _mm_setr_ps(p0.y, p1.y, p2.y, p3.y),
                _mm_setr_ps(p0.z, p1.z, p2.z, p3.z)});
        }
    }
};

struct Reach
{
    Fvector min, max;
};
} // namespace

static void FromAxisAngle(Fmatrix& self, const Fvector& rkAxis, float fRadians)
{
    float fCos = _cos(fRadians);
    float fSin = _sin(fRadians);
    float fOneMinusCos = 1.0f - fCos;
    float fX2 = rkAxis.x * rkAxis.x;
    float fY2 = rkAxis.y * rkAxis.y;
    float fZ2 = rkAxis.z * rkAxis.z;
    float fXYM = rkAxis.x * rkAxis.y * fOneMinusCos;
    float fXZM = rkAxis.x * rkAxis.z * fOneMinusCos;
    float fYZM = rkAxis.y * rkAxis.z * fOneMinusCos;
    float fXSin = rkAxis.x * fSin;
    float fYSin = rkAxis.y * fSin;
    float fZSin = rkAxis.z * fSin;

    self.identity();
    self._11 = fX2 * fOneMinusCos + fCos;
    self._12 = fXYM - fZSin;
    self._13 = fXZM + fYSin;
    self._21 = fXYM + fZSin;
    self._22 = fY2 * fOneMinusCos + fCos;
    self._23 = fYZM - fXSin;
    self._31 = fXZM - fYSin;
    self._32 = fYZM + fXSin;
    self._33 = fZ2 * fOneMinusCos + fCos;
}

static Fvector GetColumn(const Fmatrix& self, int index)
{
    return {self.m[0][index], self.m[1][index], self.m[2][index]};
}

static Fmatrix RotationForAngles(const float* afAngle)
{
    float fCos0 = _cos(afAngle[0]);
    float fSin0 = _sin(afAngle[0]);
    float fCos1 = _cos(afAngle[1]);
    float fSin1 = _sin(afAngle[1]);
    Fvector kAxis = Fvector().set(fCos0 * fSin1, fSin0 * fSin1, fCos1);
    Fmatrix kRot;
    FromAxisAngle(kRot, kAxis, afAngle[2]);
    return kRot;
}

// How far the points reach along the columns of the rotation.
static Reach ReachAlong(const Fmatrix& rot, const BoxPoints& points)
{
    __m128 min[3], max[3];
    for (int axis = 0; axis < 3; ++axis)
    {
        const __m128 x = _mm_set1_ps(rot.m[0][axis]);
        const __m128 y = _mm_set1_ps(rot.m[1][axis]);
        const __m128 z = _mm_set1_ps(rot.m[2][axis]);
        min[axis] = _mm_set1_ps(flt_max);
        max[axis] = _mm_set1_ps(-flt_max);
        for (const BoxPoints::Four& four : points.fours)
        {
            const __m128 at =
                _mm_add_ps(_mm_add_ps(_mm_mul_ps(four.x, x), _mm_mul_ps(four.y, y)), _mm_mul_ps(four.z, z));
            min[axis] = _mm_min_ps(min[axis], at);
            max[axis] = _mm_max_ps(max[axis], at);
        }
    }

    // The least and the greatest of every row of four.
    __m128 none = _mm_setzero_ps();
    _MM_TRANSPOSE4_PS(min[0], min[1], min[2], none);
    const __m128 least = _mm_min_ps(_mm_min_ps(min[0], min[1]), _mm_min_ps(min[2], none));
    none = _mm_setzero_ps();
    _MM_TRANSPOSE4_PS(max[0], max[1], max[2], none);
    const __m128 greatest = _mm_max_ps(_mm_max_ps(max[0], max[1]), _mm_max_ps(max[2], none));

    alignas(16) float from[4], to[4];
    _mm_store_ps(from, least);
    _mm_store_ps(to, greatest);
    return {{from[0], from[1], from[2]}, {to[0], to[1], to[2]}};
}

//----------------------------------------------------------------------------
static float BoxVolume(const float* afAngle, void* pvUserData)
{
    const auto [kMin, kMax] = ReachAlong(RotationForAngles(afAngle), *static_cast<const BoxPoints*>(pvUserData));
    return (kMax.x - kMin.x) * (kMax.y - kMin.y) * (kMax.z - kMin.z);
}
//----------------------------------------------------------------------------
static void MinimalBoxForAngles(const BoxPoints& points, const float* afAngle, MagicBox3& rkBox)
{
    const Fmatrix kRot = RotationForAngles(afAngle);
    const auto [kMin, kMax] = ReachAlong(kRot, points);

    Fvector kMid = Fvector().add(kMax, kMin).mul(0.5f);
    Fvector kRng = Fvector().sub(kMax, kMin).mul(0.5f);

    rkBox.Axis(0) = GetColumn(kRot, 0);
    rkBox.Axis(1) = GetColumn(kRot, 1);
    rkBox.Axis(2) = GetColumn(kRot, 2);
    rkBox.Extent(0) = kRng.x;
    rkBox.Extent(1) = kRng.y;
    rkBox.Extent(2) = kRng.z;
    // The middle is known along the axes and goes back by them: the rotation itself would turn it the same way again.
    rkBox.Center() = Fvector().mul(rkBox.Axis(0), kMid.x).mad(rkBox.Axis(1), kMid.y).mad(rkBox.Axis(2), kMid.z);
}
//----------------------------------------------------------------------------
MagicBox3 MagicMinBox(int iQuantity, const Fvector* akPoint)
{
    int iMaxLevel = 8;
    int iMaxBracket = 8;
    int iMaxIterations = 32;
    const ScratchScope scratch;
    BoxPoints points(scratch, iQuantity, akPoint);
    MinimizeND<3> kMinimizer(BoxVolume, iMaxLevel, iMaxBracket, iMaxIterations, &points);

    float afA0[3] = {0.0f, 0.0f, 0.0f};

    float afA1[3] = {PI, PI_DIV_2, PI};

    // compute some samples to narrow down the search region
    float fMinVolume = flt_max;
    float afAngle[3], afAInitial[3];
    const int iMax = 3;
    for (int i0 = 0; i0 <= iMax; i0++)
    {
        afAngle[0] = afA0[0] + i0 * (afA1[0] - afA0[0]) / iMax;
        for (int i1 = 0; i1 <= iMax; i1++)
        {
            afAngle[1] = afA0[1] + i1 * (afA1[1] - afA0[1]) / iMax;
            for (int i2 = 0; i2 <= iMax; i2++)
            {
                afAngle[2] = afA0[2] + i2 * (afA1[2] - afA0[2]) / iMax;
                float fVolume = BoxVolume(afAngle, &points);
                if (fVolume < fMinVolume)
                {
                    fMinVolume = fVolume;
                    afAInitial[0] = afAngle[0];
                    afAInitial[1] = afAngle[1];
                    afAInitial[2] = afAngle[2];
                }
            }
        }
    }

    float afAMin[3], fVMin;
    kMinimizer.GetMinimum(afA0, afA1, afAInitial, afAMin, fVMin);

    MagicBox3 kBox;
    MinimalBoxForAngles(points, afAMin, kBox);
    return kBox;
}
//----------------------------------------------------------------------------
