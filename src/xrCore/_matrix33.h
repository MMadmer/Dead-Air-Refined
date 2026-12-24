#pragma once

#include "_vector3d.h"
#include "_matrix.h"

struct Fmatrix33
{
public:
    using Self = Fmatrix33;
    using SelfRef = Self&;
    using SelfCRef = const Self&;

public:
    union
    {
        struct // Direct definition
        {
            float _11, _12, _13;
            float _21, _22, _23;
            float _31, _32, _33;
        };
        struct
        {
            Fvector i;
            Fvector j;
            Fvector k;
        };
        float m[3][3]; // Array
    };
    // Class members
    IC SelfRef set(SelfCRef a)
    {
        std::memcpy(this, &a, 9 * sizeof(float));
        return *this;
    }
    IC SelfRef set(const Fmatrix& a)
    {
        _11 = a._11;
        _12 = a._12;
        _13 = a._13;
        _21 = a._21;
        _22 = a._22;
        _23 = a._23;
        _31 = a._31;
        _32 = a._32;
        _33 = a._33;
        return *this;
    }
    IC SelfRef identity()
    {
        _11 = 1.f;
        _12 = 0.f;
        _13 = 0.f;
        _21 = 0.f;
        _22 = 1.f;
        _23 = 0.f;
        _31 = 0.f;
        _32 = 0.f;
        _33 = 1.f;
        return *this;
    }

    IC void transform_dir(Fvector3& dest, const Fvector3& v) const // preferred to use
    {
        dest.x = v.x * _11 + v.y * _21;
        dest.y = v.x * _12 + v.y * _22;
        dest.z = v.x * _13 + v.y * _23;
    }
    IC void transform_dir(Fvector3& v) const
    {
        Fvector3 res;
        transform_dir(res, v);
        v.set(res);
    }
};

inline bool _valid(const Fmatrix33& m)
{
    return _valid(m.i) && _valid(m.j) && _valid(m.k);
}
