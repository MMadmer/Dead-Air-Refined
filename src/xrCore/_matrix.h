#pragma once
#ifndef __M__
#define __M__
#include "_vector2.h"
#include "_vector3d.h"
#include "_vector4.h"
#include "_std_extensions.h" // _valid<float>
/*
* Row-column order, ie (*this)[Row][Col].
* Same as:
* m11 m12 m13 m14 first row.
* m21 m22 m23 m24 second row.
* m31 m32 m33 m34 third row.
* m41 m42 m43 m44 fourth row.
* Translation is (m41, m42, m43), (m14, m24, m34, m44) = (0, 0, 0, 1).
* Stored in memory as m11 m12 m13 m14 m21...
*
* Multiplication rules:
*
* [x'y'z'1] = [xyz1][M]
*
* x' = x*m11 + y*m21 + z*m31 + m41
* y' = x*m12 + y*m22 + z*m32 + m42
* z' = x*m13 + y*m23 + z*m33 + m43
* 1' = 0 + 0 + 0 + m44
*/

// NOTE_1: positive angle means clockwise rotation
// NOTE_2: mul(A,B) means transformation B, followed by A
// NOTE_3: I,J,K,C equals to R,N,D,T
// NOTE_4: The rotation sequence is ZXY

struct Fquaternion;

struct Fmatrix
{
    using TYPE     = float;
    using Self     = Fmatrix;
    using SelfRef  = Self&;
    using SelfCRef = const Self&;

    // The rows, the fourth of each beside it: sixteen floats one after another.
    Fvector i;
    float _14_;
    Fvector j;
    float _24_;
    Fvector k;
    float _34_;
    Fvector c;
    float _44_;

    [[nodiscard]] ICF float* operator[](size_t row) { return reinterpret_cast<float*>(this) + row * 4; }
    [[nodiscard]] ICF const float* operator[](size_t row) const { return reinterpret_cast<const float*>(this) + row * 4; }

    // Class members
    ICF SelfRef set(const Self& a)
    {
        i.set(a.i);
        _14_ = a._14_;
        j.set(a.j);
        _24_ = a._24_;
        k.set(a.k);
        _34_ = a._34_;
        c.set(a.c);
        _44_ = a._44_;
        return *this;
    }

    ICF SelfRef set(const Fvector& R, const Fvector& N, const Fvector& D, const Fvector& C)
    {
        i.set(R);
        _14_ = 0;
        j.set(N);
        _24_ = 0;
        k.set(D);
        _34_ = 0;
        c.set(C);
        _44_ = 1;
        return *this;
    }

    SelfRef identity();
    SelfRef rotation(const Fquaternion& Q);
    SelfRef mk_xform(const Fquaternion& Q, const Fvector& V);

    // Multiply RES = A[4x4]*B[4x4] (WITH projection)
    SelfRef mul(const Self& A, const Self& B);

    // Multiply RES = A[4x3]*B[4x3] (no projection), faster than ordinary multiply
    SelfRef mul_43(const Self& A, const Self& B);

    IC SelfRef mulA_44(const Self& A) // mul after
    {
        Self B;
        B.set(*this);
        mul(A, B);
        return *this;
    };

    IC SelfRef mulB_44(const Self& B) // mul before
    {
        Self A;
        A.set(*this);
        mul(A, B);
        return *this;
    };
    ICF SelfRef mulA_43(const Self& A) // mul after (no projection)
    {
        Self B;
        B.set(*this);
        mul_43(A, B);
        return *this;
    };
    ICF SelfRef mulB_43(const Self& B) // mul before (no projection)
    {
        Self A;
        A.set(*this);
        mul_43(A, B);
        return *this;
    };

    SelfRef invert(const Self& a); // important: this is 4x3 invert, not the 4x4 one
    bool invert_b(const Self& a); // important: this is 4x3 invert, not the 4x4 one
    SelfRef invert_44(const Self& a);

    IC SelfRef invert() // slower than invert other matrix
    {
        Self a;
        a.set(*this);
        invert(a);
        return *this;
    }

    SelfRef transpose(const Self& matSource); // faster version of transpose

    IC SelfRef transpose() // self transpose - slower
    {
        Self a;
        a.set(*this);
        transpose(a);
        return *this;
    }

    IC SelfRef translate(const Fvector& Loc) // setup translation matrix
    {
        identity();
        c.set(Loc.x, Loc.y, Loc.z);
        return *this;
    }

    IC SelfRef translate(float _x, float _y, float _z) // setup translation matrix
    {
        identity();
        c.set(_x, _y, _z);
        return *this;
    }

    IC SelfRef translate_over(const Fvector& Loc) // modify only translation
    {
        c.set(Loc.x, Loc.y, Loc.z);
        return *this;
    }

    IC SelfRef translate_over(float _x, float _y, float _z) // modify only translation
    {
        c.set(_x, _y, _z);
        return *this;
    }

    IC SelfRef translate_add(const Fvector& Loc) // combine translation
    {
        c.add(Loc);
        return *this;
    }

    IC SelfRef scale(float x, float y, float z) // setup scale matrix
    {
        identity();
        i.x = x;
        j.y = y;
        k.z = z;
        return *this;
    }

    IC SelfRef scale(const Fvector& v) // setup scale matrix
    {
        return scale(v.x, v.y, v.z);
    }

    SelfRef rotateX(float Angle); // rotation about X axis
    SelfRef rotateY(float Angle); // rotation about Y axis
    SelfRef rotateZ(float Angle); // rotation about Z axis

    SelfRef rotation(const Fvector& vdir, const Fvector& vnorm);

    SelfRef mapXYZ();
    SelfRef mapXZY();
    SelfRef mapYXZ();
    SelfRef mapYZX();
    SelfRef mapZXY();
    SelfRef mapZYX();

    SelfRef rotation(const Fvector& axis, float Angle);

    // mirror X
    IC SelfRef mirrorX()
    {
        identity();
        i.x = -1;
        return *this;
    }

    IC SelfRef mirrorX_over()
    {
        i.x = -1;
        return *this;
    }

    IC SelfRef mirrorX_add()
    {
        i.x *= -1;
        return *this;
    }

    // mirror Y
    IC SelfRef mirrorY()
    {
        identity();
        j.y = -1;
        return *this;
    }

    IC SelfRef mirrorY_over()
    {
        j.y = -1;
        return *this;
    }

    IC SelfRef mirrorY_add()
    {
        j.y *= -1;
        return *this;
    }

    // mirror Z
    IC SelfRef mirrorZ()
    {
        identity();
        k.z = -1;
        return *this;
    }

    IC SelfRef mirrorZ_over()
    {
        k.z = -1;
        return *this;
    }

    IC SelfRef mirrorZ_add()
    {
        k.z *= -1;
        return *this;
    }

    SelfRef mul(const Self& A, float v);
    SelfRef mul(float v);
    SelfRef div(const Self& A, float v);
    SelfRef div(float v);

    // fov
    IC SelfRef build_projection(float fFOV, float fAspect, float fNearPlane, float fFarPlane)
    {
        return build_projection_HAT(tanf(fFOV / 2.f), fAspect, fNearPlane, fFarPlane);
    }

    // half_fov-angle-tangent
    IC SelfRef build_projection_HAT(float HAT, float fAspect, float fNearPlane, float fFarPlane)
    {
        VERIFY(_abs(fFarPlane - fNearPlane) > EPS_S);
        VERIFY(_abs(HAT) > EPS_S);

        float cot = 1.0f / HAT;
        float w = fAspect * cot;
        float h = 1.0f * cot;
        float Q = fFarPlane / (fFarPlane - fNearPlane);

        i.x = w;
        i.y = 0;
        i.z = 0;
        _14_ = 0;
        j.x = 0;
        j.y = h;
        j.z = 0;
        _24_ = 0;
        k.x = 0;
        k.y = 0;
        k.z = Q;
        _34_ = 1.0f;
        c.x = 0;
        c.y = 0;
        c.z = -Q * fNearPlane;
        _44_ = 0;
        return *this;
    }

    IC SelfRef build_projection_ortho(float w, float h, float zn, float zf)
    {
        i.x = 2.0f / w;
        i.y = 0;
        i.z = 0;
        _14_ = 0;
        j.x = 0;
        j.y = 2.0f / h;
        j.z = 0;
        _24_ = 0;
        k.x = 0;
        k.y = 0;
        k.z = 1.0f / (zf - zn);
        _34_ = 0;
        c.x = 0;
        c.y = 0;
        c.z = zn / (zn - zf);
        _44_ = 1.0f;
        return *this;
    }

    IC SelfRef build_camera(const Fvector& vFrom, const Fvector& vAt, const Fvector& vWorldUp)
    {
        // Get the z basis vector3, which points straight ahead. This is the
        // difference from the eyepoint to the lookat point.
        Fvector vView;
        vView.sub(vAt, vFrom).normalize();

        // Get the dot product, and calculate the projection of the z basis
        // vector3 onto the up vector3. The projection is the y basis vector3.
        float fDotProduct = vWorldUp.dotproduct(vView);

        Fvector vUp;
        vUp.mul(vView, -fDotProduct).add(vWorldUp).normalize();

        // The x basis vector3 is found simply with the cross product of the y
        // and z basis vectors
        Fvector vRight;
        vRight.crossproduct(vUp, vView);

        // Start building the Device.mView. The first three rows contains the basis
        // vectors used to rotate the view to point at the lookat point
        i.x = vRight.x;
        i.y = vUp.x;
        i.z = vView.x;
        _14_ = 0.0f;
        j.x = vRight.y;
        j.y = vUp.y;
        j.z = vView.y;
        _24_ = 0.0f;
        k.x = vRight.z;
        k.y = vUp.z;
        k.z = vView.z;
        _34_ = 0.0f;

        // Do the translation values (rotations are still about the eyepoint)
        c.x = -vFrom.dotproduct(vRight);
        c.y = -vFrom.dotproduct(vUp);
        c.z = -vFrom.dotproduct(vView);
        _44_ = 1.0f;
        return *this;
    }

    IC SelfRef build_camera_dir(const Fvector& vFrom, const Fvector& vView, const Fvector& vWorldUp)
    {
        // Get the dot product, and calculate the projection of the z basis
        // vector3 onto the up vector3. The projection is the y basis vector3.
        float fDotProduct = vWorldUp.dotproduct(vView);

        Fvector vUp;
        vUp.mul(vView, -fDotProduct).add(vWorldUp).normalize();

        // The x basis vector3 is found simply with the cross product of the y
        // and z basis vectors
        Fvector vRight;
        vRight.crossproduct(vUp, vView);

        // Start building the Device.mView. The first three rows contains the basis
        // vectors used to rotate the view to point at the lookat point
        i.x = vRight.x;
        i.y = vUp.x;
        i.z = vView.x;
        _14_ = 0.0f;
        j.x = vRight.y;
        j.y = vUp.y;
        j.z = vView.y;
        _24_ = 0.0f;
        k.x = vRight.z;
        k.y = vUp.z;
        k.z = vView.z;
        _34_ = 0.0f;

        // Do the translation values (rotations are still about the eyepoint)
        c.x = -vFrom.dotproduct(vRight);
        c.y = -vFrom.dotproduct(vUp);
        c.z = -vFrom.dotproduct(vView);
        _44_ = 1.0f;
        return *this;
    }

    IC SelfRef inertion(const Self& mat, float v)
    {
        float iv = 1.f - v;
        for (int row = 0; row < 4; row++)
            for (int column = 0; column < 4; column++)
                (*this)[row][column] = (*this)[row][column] * v + mat[row][column] * iv;
        return *this;
    }

    ICF void transform_tiny(Fvector& dest, const Fvector& v) const // preferred to use
    {
        dest.x = v.x * i.x + v.y * j.x + v.z * k.x + c.x;
        dest.y = v.x * i.y + v.y * j.y + v.z * k.y + c.y;
        dest.z = v.x * i.z + v.y * j.z + v.z * k.z + c.z;
    }

    ICF void transform_tiny32(Fvector2& dest, const Fvector& v) const // preferred to use
    {
        dest.x = v.x * i.x + v.y * j.x + v.z * k.x + c.x;
        dest.y = v.x * i.y + v.y * j.y + v.z * k.y + c.y;
    }

    ICF void transform_tiny23(Fvector& dest, const Fvector2& v) const // preferred to use
    {
        dest.x = v.x * i.x + v.y * j.x + c.x;
        dest.y = v.x * i.y + v.y * j.y + c.y;
        dest.z = v.x * i.z + v.y * j.z + c.z;
    }

    ICF void transform_dir(Fvector& dest, const Fvector& v) const // preferred to use
    {
        dest.x = v.x * i.x + v.y * j.x + v.z * k.x;
        dest.y = v.x * i.y + v.y * j.y + v.z * k.y;
        dest.z = v.x * i.z + v.y * j.z + v.z * k.z;
    }

    ICF void transform(Fvector4& dest, const Fvector& v) const // preferred to use
    {
        dest.w = v.x * _14_ + v.y * _24_ + v.z * _34_ + _44_;
        dest.x = (v.x * i.x + v.y * j.x + v.z * k.x + c.x) / dest.w;
        dest.y = (v.x * i.y + v.y * j.y + v.z * k.y + c.y) / dest.w;
        dest.z = (v.x * i.z + v.y * j.z + v.z * k.z + c.z) / dest.w;
    }

    ICF void transform(Fvector& dest, const Fvector& v) const // preferred to use
    {
        float iw = 1.f / (v.x * _14_ + v.y * _24_ + v.z * _34_ + _44_);
        dest.x = (v.x * i.x + v.y * j.x + v.z * k.x + c.x) * iw;
        dest.y = (v.x * i.y + v.y * j.y + v.z * k.y + c.y) * iw;
        dest.z = (v.x * i.z + v.y * j.z + v.z * k.z + c.z) * iw;
    }

    ICF void transform(Fvector4& dest, const Fvector4& v) const // preferred to use
    {
        dest.w = v.x * _14_ + v.y * _24_ + v.z * _34_ + v.w * _44_;
        dest.x = v.x * i.x + v.y * j.x + v.z * k.x + v.w * c.x;
        dest.y = v.x * i.y + v.y * j.y + v.z * k.y + v.w * c.y;
        dest.z = v.x * i.z + v.y * j.z + v.z * k.z + v.w * c.z;
    }

    ICF void transform_tiny(Fvector& v) const
    {
        Fvector res;
        transform_tiny(res, v);
        v.set(res);
    }

    ICF void transform(Fvector& v) const
    {
        Fvector res;
        transform(res, v);
        v.set(res);
    }
    ICF void transform_dir(Fvector& v) const
    {
        Fvector res;
        transform_dir(res, v);
        v.set(res);
    }

    SelfRef setHPB(float h, float p, float b);
    IC SelfRef setXYZ(float x, float y, float z) { return setHPB(y, x, z); }
    IC SelfRef setXYZ(Fvector const& xyz) { return setHPB(xyz.y, xyz.x, xyz.z); }
    IC SelfRef setXYZi(float x, float y, float z) { return setHPB(-y, -x, -z); }
    IC SelfRef setXYZi(Fvector const& xyz) { return setHPB(-xyz.y, -xyz.x, -xyz.z); }
    //
    void getHPB(float& h, float& p, float& b) const;
    IC void getHPB(Fvector& hpb) const { getHPB(hpb.x, hpb.y, hpb.z); }
    IC void getXYZ(float& x, float& y, float& z) const { getHPB(y, x, z); }
    IC void getXYZ(Fvector& xyz) const { getXYZ(xyz.x, xyz.y, xyz.z); }

    IC void getXYZi(float& x, float& y, float& z) const
    {
        getHPB(y, x, z);
        x *= -1.f;
        y *= -1.f;
        z *= -1.f;
    }

    IC void getXYZi(Fvector& xyz) const
    {
        getXYZ(xyz.x, xyz.y, xyz.z);
        xyz.mul(-1.f);
    }
};

inline bool _valid(const Fmatrix& m)
{
    return _valid(m.i) && _valid(m._14_) && _valid(m.j) && _valid(m._24_)
        && _valid(m.k) && _valid(m._34_) && _valid(m.c) && _valid(m._44_);
}

extern Fmatrix Fidentity;

#endif
