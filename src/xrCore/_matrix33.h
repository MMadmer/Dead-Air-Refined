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
    Fvector i;
    Fvector j;
    Fvector k;

    [[nodiscard]] ICF float* operator[](size_t row) { return reinterpret_cast<float*>(this) + row * 3; }
    [[nodiscard]] ICF const float* operator[](size_t row) const { return reinterpret_cast<const float*>(this) + row * 3; }

    // Class members
    IC SelfRef set(SelfCRef a)
    {
        std::memcpy(this, &a, 9 * sizeof(float));
        return *this;
    }
    IC SelfRef set(const Fmatrix& a)
    {
        i.x = a.i.x;
        i.y = a.i.y;
        i.z = a.i.z;
        j.x = a.j.x;
        j.y = a.j.y;
        j.z = a.j.z;
        k.x = a.k.x;
        k.y = a.k.y;
        k.z = a.k.z;
        return *this;
    }
    IC SelfRef identity()
    {
        i.x = 1.f;
        i.y = 0.f;
        i.z = 0.f;
        j.x = 0.f;
        j.y = 1.f;
        j.z = 0.f;
        k.x = 0.f;
        k.y = 0.f;
        k.z = 1.f;
        return *this;
    }

    IC void transform_dir(Fvector3& dest, const Fvector3& v) const // preferred to use
    {
        dest.x = v.x * i.x + v.y * j.x;
        dest.y = v.x * i.y + v.y * j.y;
        dest.z = v.x * i.z + v.y * j.z;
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
