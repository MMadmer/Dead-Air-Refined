#pragma once
#ifndef MATH_UTILS_H
#define MATH_UTILS_H
#include "xrCore/_fbox.h"
#include "xrCore/_obb.h"
#include "xrCore/_std_extensions.h"
#ifdef DEBUG
#include "xrCore/dump_string.h"
#endif
constexpr float phInfinity = std::numeric_limits<float>::infinity();

struct Fquaternion;

IC Fvector& cast_fv(float* fp) { return *((Fvector*)fp); }
IC const Fvector& cast_fv(const float* fp) { return *((const Fvector*)fp); }
// XXX: Not used, but move to xrMiscMath
// void twoq_2w(const Fquaternion& q1, const Fquaternion& q2, float dt, Fvector& w) noexcept;

IC float to_mag_and_dir(const Fvector& in_v, Fvector& out_v)
{
    float mag = in_v.magnitude();
    if (!fis_zero(mag))
        out_v.mul(in_v, 1.f / mag);
    else
        out_v.set(0.f, 0.f, 0.f);
    return mag;
}

IC float to_mag_and_dir(Fvector& in_out_v) { return to_mag_and_dir(in_out_v, in_out_v); }
IC void prg_pos_on_axis(const Fvector& in_ax_p, const Fvector& in_ax_d, Fvector& in_out_pos)
{
    in_out_pos.sub(in_ax_p);
    float ax_mag = in_ax_d.magnitude();
    float prg = in_out_pos.dotproduct(in_ax_d) / ax_mag;
    in_out_pos.set(in_ax_d);
    in_out_pos.mul(prg / ax_mag);
    in_out_pos.add(in_ax_p);
}
IC bool check_obb_sise(const Fobb& obb)
{
    return (
        !fis_zero(obb.m_halfsize.x, EPS_L) || !fis_zero(obb.m_halfsize.y, EPS_L) || !fis_zero(obb.m_halfsize.z, EPS_L));
}

IC float fsignum(float val) { return val < 0.f ? -1.f : 1.f; }
IC void save_max(float& max, float val)
{
    if (val > max)
        max = val;
}
IC void save_min(float& min, float val)
{
    if (val < min)
        min = val;
}

IC void limit_above(float& val, float limit)
{
    if (val > limit)
        val = limit;
}

IC void TransferenceToThrowVel(Fvector& in_transference_out_vel, float time, float gravity_accel)
{
    in_transference_out_vel.mul(1.f / time);
    in_transference_out_vel.y += time * gravity_accel / 2.f;
}
IC float ThrowMinVelTime(const Fvector& transference, float gravity_accel)
{
    return _sqrt(2.f * transference.magnitude() / gravity_accel);
}
// returns num result, tgA result tangents of throw angle
IC u8 TransferenceAndThrowVelToTgA(
    const Fvector& transference, float throw_vel, float gravity_accel, Fvector2& tgA, float& s)
{
    float sqx = transference.x * transference.x + transference.z * transference.z;
    float sqv = throw_vel * throw_vel;
    float sqD4 = 1.f - gravity_accel / (sqv * sqv) * (2.f * transference.y * sqv + gravity_accel * sqx);
    if (sqD4 < 0.f)
        return 0;
    s = _sqrt(sqx);
    float mlt = sqv / (gravity_accel * s);
    if (sqD4 == 0.f)
    {
        tgA.x = tgA.y = mlt;
        return 1;
    }
    float D4 = _sqrt(sqD4);
    tgA.x = mlt * (1.f - D4);
    tgA.y = mlt * (1.f + D4);
    return 2;
}
IC u8 TransferenceAndThrowVelToTgA(const Fvector& transference, float throw_vel, float gravity_accel, Fvector2& tgA)
{
    float s;
    return TransferenceAndThrowVelToTgA(transference, throw_vel, gravity_accel, tgA, s);
}
IC u8 TransferenceAndThrowVelToThrowDir(
    const Fvector& transference, float throw_vel, float gravity_accel, Fvector throw_dir[2])
{
    throw_dir[0] = throw_dir[1] = transference;
    Fvector2 tgA;
    float s;
    u8 ret = TransferenceAndThrowVelToTgA(transference, throw_vel, gravity_accel, tgA, s);
    switch (ret)
    {
    case 0: return 0; break;
    case 2: throw_dir[1].y = tgA.y * s; throw_dir[1].normalize();
    case 1:
        throw_dir[0].y = tgA.x * s;
        throw_dir[0].normalize();
        break;
    default: NODEFAULT;
    }
    return ret;
}
#define MAX_OF(x, on_x, y, on_y, z, on_z) \
    if (x > y)                            \
    {                                     \
        if (x > z)                        \
        {                                 \
            on_x;                         \
        }                                 \
        else                              \
        {                                 \
            on_z;                         \
        }                                 \
    }                                     \
    else                                  \
    \
{                                  \
        if (y > z)                        \
        {                                 \
            on_y;                         \
        }                                 \
        else                              \
        {                                 \
            on_z;                         \
        }                                 \
    \
}

#define MIN_OF(x, on_x, y, on_y, z, on_z) \
    if (x < y)                            \
    {                                     \
        if (x < z)                        \
        {                                 \
            on_x;                         \
        }                                 \
        else                              \
        {                                 \
            on_z;                         \
        }                                 \
    }                                     \
    else                                  \
    \
{                                  \
        if (y < z)                        \
        {                                 \
            on_y;                         \
        }                                 \
        else                              \
        {                                 \
            on_z;                         \
        }                                 \
    \
}

#define SORT(x, on_x1, on_x2, on_x3, y, on_y1, on_y2, on_y3, z, on_z1, on_z2, on_z3) \
    if (x < y)                                                                       \
    {                                                                                \
        if (x < z)                                                                   \
        {                                                                            \
            if (y < z)                                                               \
            {                                                                        \
                on_z1;                                                               \
                on_y2;                                                               \
                on_x3;                                                               \
            }                                                                        \
            else                                                                     \
            {                                                                        \
                on_z2;                                                               \
                on_y1;                                                               \
                on_x3;                                                               \
            }                                                                        \
        }                                                                            \
        else                                                                         \
        {                                                                            \
            on_x2;                                                                   \
            on_y1;                                                                   \
            on_z3;                                                                   \
        }                                                                            \
    }                                                                                \
    else                                                                             \
    \
{                                                                             \
        if (y < z)                                                                   \
        {                                                                            \
            if (x > z)                                                               \
            {                                                                        \
                on_x1;                                                               \
                on_z2;                                                               \
                on_y3;                                                               \
            }                                                                        \
            else                                                                     \
            {                                                                        \
                on_z1;                                                               \
                on_x2;                                                               \
                on_y3;                                                               \
            }                                                                        \
        }                                                                            \
        else                                                                         \
        {                                                                            \
            on_x1;                                                                   \
            on_y2;                                                                   \
            on_z3;                                                                   \
        }                                                                            \
    \
}
//////////////////////////////////////////////////////////////////////////////////////

IC float DET(const Fmatrix& a)
{
    return ((a.i.x * (a.j.y * a.k.z - a.j.z * a.k.y) - a.i.y * (a.j.x * a.k.z - a.j.z * a.k.x) +
        a.i.z * (a.j.x * a.k.y - a.j.y * a.k.x)));
}

IC bool valid_pos(const Fvector& P, const Fbox& B)
{
    Fbox BB = B;
    BB.grow(100000);
    return !!BB.contains(P);
}

#ifdef DEBUG
const float DET_CHECK_EPS = 0.15f; // scale -35%  !? ;)
const float DET_CHECK_FATAL_EPS = 0.8f; // scale -35%  !? ;)
#define VERIFY_RMATRIX(M)                                  \
    {                                                      \
        float d = DET(M);                                  \
        if (!fsimilar(d, 1.f, DET_CHECK_EPS))              \
        {                                                  \
            Msg("! matrix: %s ", get_string(M).c_str());   \
            Msg("! determinant: %f ", d);                  \
            Msg("! Is not valid rotational matrix");       \
            VERIFY(fsimilar(d, 1.f, DET_CHECK_FATAL_EPS)); \
        }                                                  \
    };
#else
#define VERIFY_RMATRIX(M)
#endif

#endif // include guard
