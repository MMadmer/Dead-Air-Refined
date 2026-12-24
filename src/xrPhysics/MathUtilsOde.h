#pragma once

#pragma warning(push)
#pragma warning(disable : 4995)
#pragma warning(disable : 4267)
#include <ode/common.h>
#include <ode/odemath.h>
#include <ode/objects.h>
#include <ode/rotation.h>
#include <ode/compatibility.h>
#include <ode/collision.h>
#include <ode/matrix.h>

#include "MathUtils.h"
#include "ode_redefine.h"

IC void dVectorSet(float* vd, const float* vs)
{
    vd[0] = vs[0];
    vd[1] = vs[1];
    vd[2] = vs[2];
}

IC void dVectorSetInvert(float* vd, const float* vs)
{
    vd[0] = -vs[0];
    vd[1] = -vs[1];
    vd[2] = -vs[2];
}

IC void dVectorSetZero(float* vd)
{
    vd[0] = 0.f;
    vd[1] = 0.f;
    vd[2] = 0.f;
}

IC void dVector4Set(float* vd, const float* vs)
{
    vd[0] = vs[0];
    vd[1] = vs[1];
    vd[2] = vs[2];
    vd[3] = vs[3];
}

IC void dVector4SetZero(float* vd)
{
    vd[0] = 0.f;
    vd[1] = 0.f;
    vd[2] = 0.f;
    vd[3] = 0.f;
}

IC void dQuaternionSet(float* vd, const float* vs) { dVector4Set(vd, vs); }
IC void dVectorAdd(float* v, const float* av)
{
    v[0] += av[0];
    v[1] += av[1];
    v[2] += av[2];
}
IC void dVectorAddMul(float* v, const float* ad, float mul)
{
    v[0] += ad[0] * mul;
    v[1] += ad[1] * mul;
    v[2] += ad[2] * mul;
}
IC void dVectorAdd(float* v, const float* av0, const float* av1)
{
    v[0] = av0[0] + av1[0];
    v[1] = av0[1] + av1[1];
    v[2] = av0[2] + av1[2];
}

IC void dVectorSub(float* v, const float* av)
{
    v[0] -= av[0];
    v[1] -= av[1];
    v[2] -= av[2];
}

IC void dVectorSub(float* v, const float* av1, const float* av0)
{
    v[0] = av1[0] - av0[0];
    v[1] = av1[1] - av0[1];
    v[2] = av1[2] - av0[2];
}
IC void dVectorInvert(float* v)
{
    v[0] = -v[0];
    v[1] = -v[1];
    v[2] = -v[2];
}
IC void dVectorMul(float* v, float mt)
{
    v[0] *= mt;
    v[1] *= mt;
    v[2] *= mt;
}
IC void dVectorMul(float* res, const float* av, float mt)
{
    res[0] = av[0] * mt;
    res[1] = av[1] * mt;
    res[2] = av[2] * mt;
}
IC void dVectorInterpolate(float* v, float* to, float k) // changes to
{
    dVectorMul(v, 1.f - k);
    dVectorMul(to, k);
    dVectorAdd(v, to);
}

IC void dVectorDeviation(const float* vector3_from, const float* vector3_to, float* vector_dev)
{
    dVectorSub(vector_dev, vector3_to, vector3_from);
}

IC void dVectorDeviationAdd(const float* vector3_from, const float* vector3_to, float* vector_dev)
{
    vector_dev[0] += vector3_from[0] - vector3_to[0];
    vector_dev[1] += vector3_from[1] - vector3_to[1];
    vector_dev[2] += vector3_from[2] - vector3_to[2];
}

IC void dMatrixSmallDeviation(const float* matrix33_from, const float* matrix33_to, float* vector_dev)
{
    vector_dev[0] = matrix33_from[10] - matrix33_to[10];
    vector_dev[1] = matrix33_from[2] - matrix33_to[2];
    vector_dev[2] = matrix33_from[4] - matrix33_to[4];
}

IC void dMatrixSmallDeviationAdd(const float* matrix33_from, const float* matrix33_to, float* vector_dev)
{
    vector_dev[0] += matrix33_from[10] - matrix33_to[10];
    vector_dev[1] += matrix33_from[2] - matrix33_to[2];
    vector_dev[2] += matrix33_from[4] - matrix33_to[4];
}

static const dReal accurate_normalize_epsilon = 1.192092896e-05F;

ICF void accurate_normalize(float* a)
{
    dReal sqr_magnitude = a[0] * a[0] + a[1] * a[1] + a[2] * a[2];

    if (sqr_magnitude > accurate_normalize_epsilon)
    {
        dReal l = dRecipSqrt(sqr_magnitude);
        a[0] *= l;
        a[1] *= l;
        a[2] *= l;
        return;
    }

    dReal a0, a1, a2, aa0, aa1, aa2, l;
    VERIFY(a);
    a0 = a[0];
    a1 = a[1];
    a2 = a[2];
    aa0 = dFabs(a0);
    aa1 = dFabs(a1);
    aa2 = dFabs(a2);
    if (aa1 > aa0)
    {
        if (aa2 > aa1)
        {
            goto aa2_largest;
        }
        else
        { // aa1 is largest
            a0 /= aa1;
            a2 /= aa1;
            l = dRecipSqrt(a0 * a0 + a2 * a2 + 1);
            a[0] = a0 * l;
            a[1] = (float)_copysign(l, a1);
            a[2] = a2 * l;
        }
    }
    else
    {
        if (aa2 > aa0)
        {
        aa2_largest: // aa2 is largest
            a0 /= aa2;
            a1 /= aa2;
            l = dRecipSqrt(a0 * a0 + a1 * a1 + 1);
            a[0] = a0 * l;
            a[1] = a1 * l;
            a[2] = (float)_copysign(l, a2);
        }
        else
        { // aa0 is largest
            if (aa0 <= 0)
            {
                // dDEBUGMSG ("vector has zero size"); ... this messace is annoying
                a[0] = 1; // if all a's are zero, this is where we'll end up.
                a[1] = 0; // return a default unit length vector.
                a[2] = 0;
                return;
            }
            a1 /= aa0;
            a2 /= aa0;
            l = dRecipSqrt(a1 * a1 + a2 * a2 + 1);
            a[0] = (float)_copysign(l, a0);
            a[1] = a1 * l;
            a[2] = a2 * l;
        }
    }
}

IC bool dVectorLimit(const float* v, float l, float* lv)
{
    float mag = _sqrt(dDOT(v, v));
    if (mag > l)
    {
        float f = mag / l;
        lv[0] = v[0] / f;
        lv[1] = v[1] / f;
        lv[2] = v[2] / f;
        return true;
    }
    else
    {
        dVectorSet(lv, v);
        return false;
    }
}

IC void dVectorInterpolate(float* res, const float* from, const float* to, float k) // changes to
{
    dVector3 tov;
    dVectorSet(res, from);
    dVectorSet(tov, to);
    dVectorInterpolate(res, tov, k);
}

float E_NL(dBodyID b1, dBodyID b2, const dReal* norm);

float E_NlS(dBodyID body, const dReal* norm, float norm_sign); // if body c.geom.g1 norm_sign + else -

#pragma warning(pop)
