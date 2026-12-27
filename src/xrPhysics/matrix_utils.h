#pragma once
#include "xrCore/_vector3d.h"
#include "xrCore/_quaternion.h"

IC float clamp_rotation(Fquaternion& q, float v)
{
    float angl;
    Fvector ax;
    q.get_axis_angle(ax, angl);
    float abs_angl = _abs(angl);
    if (abs_angl > v)
    {
        if (angl < 0.f)
            v = -v;
        q.rotation(ax, v);
        q.normalize();
    }
    return abs_angl;
}

IC float clamp_rotation(Fmatrix& m, float v)
{
    Fquaternion q;
    q.set(m);
    float r = clamp_rotation(q, v);
    Fvector c = m.c;
    m.rotation(q);
    m.c = c;
    return r;
}

IC void get_axis_angle(const Fmatrix& m, Fvector& ax, float& angl)
{
    Fquaternion q;
    q.set(m);
    q.get_axis_angle(ax, angl);
}

IC bool clamp_change(Fmatrix& m, const Fmatrix& start, float ml, float ma, float tl, float ta)
{
    Fmatrix diff;
    diff.mul_43(Fmatrix().invert(start), m);
    float linear_ch = diff.c.magnitude();
    bool ret = linear_ch < tl;

    if (linear_ch > ml)
        diff.c.mul(ml / linear_ch);

    if (clamp_rotation(diff, ma) > ta)
        ret = false;

    if (!ret)
        m.mul_43(start, diff);
    return ret;
}

// The angular velocity that turns one frame into the other in so many seconds, along the axes both are seen in.
IC Fvector turning_between(const Fmatrix& from, const Fmatrix& to, float seconds)
{
    const Fvector axis = Fvector()
                             .crossproduct(from.i, to.i)
                             .add(Fvector().crossproduct(from.j, to.j))
                             .add(Fvector().crossproduct(from.k, to.k))
                             .mul(0.5f);
    const float sine = axis.magnitude();
    const float cosine = 0.5f * (from.i.dotproduct(to.i) + from.j.dotproduct(to.j) + from.k.dotproduct(to.k) - 1.f);
    return Fvector().mul(axis, (sine > EPS_S ? std::atan2(sine, cosine) / sine : 1.f) / seconds);
}

IC void matrix_diff(Fvector& lv, Fvector& aw, const Fmatrix& m0, const Fmatrix& m1, float dt)
{
    lv.sub(m1.c, m0.c).div(dt);
    aw = turning_between(m0, m1, dt);
}
