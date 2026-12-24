#include "stdafx.h"

#include "xrCore/_matrix.h"
#include "xrCore/_quaternion.h"
#include "xrCore/xrDebug_macros.h"
#include "xrCore/xrDebug.h"

#include <limits>
#include <xmmintrin.h>

Fmatrix Fidentity = Fmatrix().identity();

Fmatrix& Fmatrix::rotation(const Fquaternion& Q)
{
	float xx = Q.x*Q.x;
	float yy = Q.y*Q.y;
	float zz = Q.z*Q.z;
	float xy = Q.x*Q.y;
	float xz = Q.x*Q.z;
	float yz = Q.y*Q.z;
	float wx = Q.w*Q.x;
	float wy = Q.w*Q.y;
	float wz = Q.w*Q.z;

	i.x = 1 - 2 * (yy + zz);
	i.y = 2 * (xy - wz);
	i.z = 2 * (xz + wy);
	_14_ = 0;
	j.x = 2 * (xy + wz);
	j.y = 1 - 2 * (xx + zz);
	j.z = 2 * (yz - wx);
	_24_ = 0;
	k.x = 2 * (xz - wy);
	k.y = 2 * (yz + wx);
	k.z = 1 - 2 * (xx + yy);
	_34_ = 0;
	c.x = 0;
	c.y = 0;
	c.z = 0;
	_44_ = 1;
	return *this;
}

Fmatrix& Fmatrix::mk_xform(const Fquaternion& Q, const Fvector& V)
{
	float xx = Q.x*Q.x;
	float yy = Q.y*Q.y;
	float zz = Q.z*Q.z;
	float xy = Q.x*Q.y;
	float xz = Q.x*Q.z;
	float yz = Q.y*Q.z;
	float wx = Q.w*Q.x;
	float wy = Q.w*Q.y;
	float wz = Q.w*Q.z;

	i.x = 1 - 2 * (yy + zz);
	i.y = 2 * (xy - wz);
	i.z = 2 * (xz + wy);
	_14_ = 0;
	j.x = 2 * (xy + wz);
	j.y = 1 - 2 * (xx + zz);
	j.z = 2 * (yz - wx);
	_24_ = 0;
	k.x = 2 * (xz - wy);
	k.y = 2 * (yz + wx);
	k.z = 1 - 2 * (xx + yy);
	_34_ = 0;
	c.x = V.x;
	c.y = V.y;
	c.z = V.z;
	_44_ = 1;
	return *this;
}

Fmatrix& Fmatrix::identity()
{
	i.x = 1;
	i.y = 0;
	i.z = 0;
	_14_ = 0;
	j.x = 0;
	j.y = 1;
	j.z = 0;
	_24_ = 0;
	k.x = 0;
	k.y = 0;
	k.z = 1;
	_34_ = 0;
	c.x = 0;
	c.y = 0;
	c.z = 0;
	_44_ = 1;
	return *this;
}

// Multiply RES = A[4x4]*B[4x4] (WITH projection)
Fmatrix& Fmatrix::mul(const Fmatrix& A, const Fmatrix& B)
{
	VERIFY((this != &A) && (this != &B));
	i.x = A.i.x * B.i.x + A.j.x * B.i.y + A.k.x * B.i.z + A.c.x * B._14_;
	i.y = A.i.y * B.i.x + A.j.y * B.i.y + A.k.y * B.i.z + A.c.y * B._14_;
	i.z = A.i.z * B.i.x + A.j.z * B.i.y + A.k.z * B.i.z + A.c.z * B._14_;
	_14_ = A._14_ * B.i.x + A._24_ * B.i.y + A._34_ * B.i.z + A._44_ * B._14_;

	j.x = A.i.x * B.j.x + A.j.x * B.j.y + A.k.x * B.j.z + A.c.x * B._24_;
	j.y = A.i.y * B.j.x + A.j.y * B.j.y + A.k.y * B.j.z + A.c.y * B._24_;
	j.z = A.i.z * B.j.x + A.j.z * B.j.y + A.k.z * B.j.z + A.c.z * B._24_;
	_24_ = A._14_ * B.j.x + A._24_ * B.j.y + A._34_ * B.j.z + A._44_ * B._24_;

	k.x = A.i.x * B.k.x + A.j.x * B.k.y + A.k.x * B.k.z + A.c.x * B._34_;
	k.y = A.i.y * B.k.x + A.j.y * B.k.y + A.k.y * B.k.z + A.c.y * B._34_;
	k.z = A.i.z * B.k.x + A.j.z * B.k.y + A.k.z * B.k.z + A.c.z * B._34_;
	_34_ = A._14_ * B.k.x + A._24_ * B.k.y + A._34_ * B.k.z + A._44_ * B._34_;

	c.x = A.i.x * B.c.x + A.j.x * B.c.y + A.k.x * B.c.z + A.c.x * B._44_;
	c.y = A.i.y * B.c.x + A.j.y * B.c.y + A.k.y * B.c.z + A.c.y * B._44_;
	c.z = A.i.z * B.c.x + A.j.z * B.c.y + A.k.z * B.c.z + A.c.z * B._44_;
	_44_ = A._14_ * B.c.x + A._24_ * B.c.y + A._34_ * B.c.z + A._44_ * B._44_;
	return *this;
}

// Multiply RES = A[4x3]*B[4x3] (no projection), faster than ordinary multiply
Fmatrix& Fmatrix::mul_43(const Fmatrix& A, const Fmatrix& B)
{
	VERIFY((this != &A) && (this != &B));
    const __m128 basisI = _mm_loadu_ps(&A.i.x);
    const __m128 basisJ = _mm_loadu_ps(&A.j.x);
    const __m128 basisK = _mm_loadu_ps(&A.k.x);

    const auto transformBasis = [&](const float* row)
    {
        const __m128 firstPair = _mm_add_ps(
            _mm_mul_ps(basisI, _mm_set1_ps(row[0])),
            _mm_mul_ps(basisJ, _mm_set1_ps(row[1])));
        return _mm_add_ps(firstPair, _mm_mul_ps(basisK, _mm_set1_ps(row[2])));
    };

    _mm_storeu_ps(&i.x, transformBasis(B[0]));
    _mm_storeu_ps(&j.x, transformBasis(B[1]));
    _mm_storeu_ps(&k.x, transformBasis(B[2]));
    _mm_storeu_ps(&c.x, _mm_add_ps(transformBasis(B[3]), _mm_loadu_ps(&A.c.x)));

    _14_ = 0.0f;
    _24_ = 0.0f;
    _34_ = 0.0f;
    _44_ = 1.0f;
	return *this;
}

Fmatrix& Fmatrix::invert(const Fmatrix& a)   // important: this is 4x3 invert, not the 4x4 one
{
	// faster than self-invert
	float fDetInv = (a.i.x * (a.j.y * a.k.z - a.j.z * a.k.y) -
		a.i.y * (a.j.x * a.k.z - a.j.z * a.k.x) +
		a.i.z * (a.j.x * a.k.y - a.j.y * a.k.x));

	VERIFY(_abs(fDetInv) > flt_zero);
	fDetInv = 1.0f / fDetInv;

	i.x = fDetInv * (a.j.y * a.k.z - a.j.z * a.k.y);
	i.y = -fDetInv * (a.i.y * a.k.z - a.i.z * a.k.y);
	i.z = fDetInv * (a.i.y * a.j.z - a.i.z * a.j.y);
	_14_ = 0.0f;

	j.x = -fDetInv * (a.j.x * a.k.z - a.j.z * a.k.x);
	j.y = fDetInv * (a.i.x * a.k.z - a.i.z * a.k.x);
	j.z = -fDetInv * (a.i.x * a.j.z - a.i.z * a.j.x);
	_24_ = 0.0f;

	k.x = fDetInv * (a.j.x * a.k.y - a.j.y * a.k.x);
	k.y = -fDetInv * (a.i.x * a.k.y - a.i.y * a.k.x);
	k.z = fDetInv * (a.i.x * a.j.y - a.i.y * a.j.x);
	_34_ = 0.0f;

	c.x = -(a.c.x * i.x + a.c.y * j.x + a.c.z * k.x);
	c.y = -(a.c.x * i.y + a.c.y * j.y + a.c.z * k.y);
	c.z = -(a.c.x * i.z + a.c.y * j.z + a.c.z * k.z);
	_44_ = 1.0f;
	return *this;
}

bool Fmatrix::invert_b(const Fmatrix& a)   // important: this is 4x3 invert, not the 4x4 one
{
	// faster than self-invert
	float fDetInv = (a.i.x * (a.j.y * a.k.z - a.j.z * a.k.y) -
		a.i.y * (a.j.x * a.k.z - a.j.z * a.k.x) +
		a.i.z * (a.j.x * a.k.y - a.j.y * a.k.x));

	if (_abs(fDetInv) <= flt_zero) return false;
	fDetInv = 1.0f / fDetInv;

	i.x = fDetInv * (a.j.y * a.k.z - a.j.z * a.k.y);
	i.y = -fDetInv * (a.i.y * a.k.z - a.i.z * a.k.y);
	i.z = fDetInv * (a.i.y * a.j.z - a.i.z * a.j.y);
	_14_ = 0.0f;

	j.x = -fDetInv * (a.j.x * a.k.z - a.j.z * a.k.x);
	j.y = fDetInv * (a.i.x * a.k.z - a.i.z * a.k.x);
	j.z = -fDetInv * (a.i.x * a.j.z - a.i.z * a.j.x);
	_24_ = 0.0f;

	k.x = fDetInv * (a.j.x * a.k.y - a.j.y * a.k.x);
	k.y = -fDetInv * (a.i.x * a.k.y - a.i.y * a.k.x);
	k.z = fDetInv * (a.i.x * a.j.y - a.i.y * a.j.x);
	_34_ = 0.0f;

	c.x = -(a.c.x * i.x + a.c.y * j.x + a.c.z * k.x);
	c.y = -(a.c.x * i.y + a.c.y * j.y + a.c.z * k.y);
	c.z = -(a.c.x * i.z + a.c.y * j.z + a.c.z * k.z);
	_44_ = 1.0f;
	return true;
}

Fmatrix& Fmatrix::invert_44(const Fmatrix& a)
{
    const float &a11 = a.i.x, &a12 = a.i.y, &a13 = a.i.z, &a14 = a._14_;
    const float &a21 = a.j.x, &a22 = a.j.y, &a23 = a.j.z, &a24 = a._24_;
    const float &a31 = a.k.x, &a32 = a.k.y, &a33 = a.k.z, &a34 = a._34_;
    const float &a41 = a.c.x, &a42 = a.c.y, &a43 = a.c.z, &a44 = a._44_;

    float mn1 = a33 * a44 - a34 * a43;
    float mn2 = a32 * a44 - a34 * a42;
    float mn3 = a32 * a43 - a33 * a42;
    float mn4 = a31 * a44 - a34 * a41;
    float mn5 = a31 * a43 - a33 * a41;
    float mn6 = a31 * a42 - a32 * a41;

    float A11 = a22 * mn1 - a23 * mn2 + a24 * mn3;
    float A12 = -(a21 * mn1 - a23 * mn4 + a24 * mn5);
    float A13 = a21 * mn2 - a22 * mn4 + a24 * mn6;
    float A14 = -(a21 * mn3 - a22 * mn5 + a23 * mn6);

    float detInv = a11 * A11 + a12 * A12 + a13 * A13 + a14 * A14;
    VERIFY(_abs(detInv) > flt_zero);

    detInv = 1.f / detInv;

    i.x = detInv * A11;
    i.y = -detInv * (a12 * mn1 - a32 * (a13 * a44 - a43 * a14) + a42 * (a13 * a34 - a33 * a14));
    i.z = detInv * (a12 * (a23 * a44 - a43 * a24) - a22 * (a13 * a44 - a43 * a14) + a42 * (a13 * a24 - a23 * a14));
    _14_ = -detInv * (a12 * (a23 * a34 - a33 * a24) - a22 * (a13 * a34 - a33 * a14) + a32 * (a13 * a24 - a23 * a14));

    j.x = detInv * A12;
    j.y = detInv * (a11 * mn1 - a31 * (a13 * a44 - a43 * a14) + a41 * (a13 * a34 - a33 * a14));
    j.z = -detInv * (a11 * (a23 * a44 - a43 * a24) - a21 * (a13 * a44 - a43 * a14) + a41 * (a13 * a24 - a23 * a14));
    _24_ = detInv * (a11 * (a23 * a34 - a33 * a24) - a21 * (a13 * a34 - a33 * a14) + a31 * (a13 * a24 - a23 * a14));

    k.x = detInv * A13;
    k.y = -detInv * (a11 * (a32 * a44 - a42 * a34) - a31 * (a12 * a44 - a42 * a14) + a41 * (a12 * a34 - a32 * a14));
    k.z = detInv * (a11 * (a22 * a44 - a42 * a24) - a21 * (a12 * a44 - a42 * a14) + a41 * (a12 * a24 - a22 * a14));
    _34_ = -detInv * (a11 * (a22 * a34 - a32 * a24) - a21 * (a12 * a34 - a32 * a14) + a31 * (a12 * a24 - a22 * a14));

    c.x = detInv * A14;
    c.y = detInv * (a11 * (a32 * a43 - a42 * a33) - a31 * (a12 * a43 - a42 * a13) + a41 * (a12 * a33 - a32 * a13));
    c.z = -detInv * (a11 * (a22 * a43 - a42 * a23) - a21 * (a12 * a43 - a42 * a13) + a41 * (a12 * a23 - a22 * a13));
    _44_ = detInv * (a11 * (a22 * a33 - a32 * a23) - a21 * (a12 * a33 - a32 * a13) + a31 * (a12 * a23 - a22 * a13));

    return *this;
}

Fmatrix& Fmatrix::transpose(const Fmatrix& matSource)
{
	i.x = matSource.i.x;
	i.y = matSource.j.x;
	i.z = matSource.k.x;
	_14_ = matSource.c.x;
	j.x = matSource.i.y;
	j.y = matSource.j.y;
	j.z = matSource.k.y;
	_24_ = matSource.c.y;
	k.x = matSource.i.z;
	k.y = matSource.j.z;
	k.z = matSource.k.z;
	_34_ = matSource.c.z;
	c.x = matSource._14_;
	c.y = matSource._24_;
	c.z = matSource._34_;
	_44_ = matSource._44_;
	return *this;
}

Fmatrix& Fmatrix::rotateX(float Angle) // rotation about X axis
{
	float cosa = _cos(Angle);
	float sina = _sin(Angle);
	i.set(1, 0, 0);
	_14_ = 0;
	j.set(0, cosa, sina);
	_24_ = 0;
	k.set(0, -sina, cosa);
	_34_ = 0;
	c.set(0, 0, 0);
	_44_ = 1;
	return *this;
}

Fmatrix& Fmatrix::rotateY(float Angle) // rotation about Y axis
{
	float cosa = _cos(Angle);
	float sina = _sin(Angle);
	i.set(cosa, 0, -sina);
	_14_ = 0;
	j.set(0, 1, 0);
	_24_ = 0;
	k.set(sina, 0, cosa);
	_34_ = 0;
	c.set(0, 0, 0);
	_44_ = 1;
	return *this;
}

Fmatrix& Fmatrix::rotateZ(float Angle) // rotation about Z axis
{
	float cosa = _cos(Angle);
	float sina = _sin(Angle);
	i.set(cosa, sina, 0);
	_14_ = 0;
	j.set(-sina, cosa, 0);
	_24_ = 0;
	k.set(0, 0, 1);
	_34_ = 0;
	c.set(0, 0, 0);
	_44_ = 1;
	return *this;
}

Fmatrix& Fmatrix::rotation(const Fvector& vdir, const Fvector& vnorm)
{
	Fvector vright;
	vright.crossproduct(vnorm, vdir).normalize();
	i.x = vright.x;
	i.y = vright.y;
	i.z = vright.z;
	_14_ = 0;
	j.x = vnorm.x;
	j.y = vnorm.y;
	j.z = vnorm.z;
	_24_ = 0;
	k.x = vdir.x;
	k.y = vdir.y;
	k.z = vdir.z;
	_34_ = 0;
	c.x = 0;
	c.y = 0;
	c.z = 0;
	_44_ = 1;
	return *this;
}

Fmatrix& Fmatrix::rotation(const Fvector& axis, float Angle)
{
	float Cosine = _cos(Angle);
	float Sine = _sin(Angle);
	i.x = axis.x * axis.x + (1 - axis.x * axis.x) * Cosine;
	i.y = axis.x * axis.y * (1 - Cosine) + axis.z * Sine;
	i.z = axis.x * axis.z * (1 - Cosine) - axis.y * Sine;
	_14_ = 0;
	j.x = axis.x * axis.y * (1 - Cosine) - axis.z * Sine;
	j.y = axis.y * axis.y + (1 - axis.y * axis.y) * Cosine;
	j.z = axis.y * axis.z * (1 - Cosine) + axis.x * Sine;
	_24_ = 0;
	k.x = axis.x * axis.z * (1 - Cosine) + axis.y * Sine;
	k.y = axis.y * axis.z * (1 - Cosine) - axis.x * Sine;
	k.z = axis.z * axis.z + (1 - axis.z * axis.z) * Cosine;
	_34_ = 0;
	c.x = 0;
	c.y = 0;
	c.z = 0;
	_44_ = 1;
	return *this;
}

Fmatrix& Fmatrix::mapXYZ() { i.set(1, 0, 0); _14_ = 0; j.set(0, 1, 0); _24_ = 0; k.set(0, 0, 1); _34_ = 0; c.set(0, 0, 0); _44_ = 1; return *this; }
Fmatrix& Fmatrix::mapXZY() { i.set(1, 0, 0); _14_ = 0; j.set(0, 0, 1); _24_ = 0; k.set(0, 1, 0); _34_ = 0; c.set(0, 0, 0); _44_ = 1; return *this; }
Fmatrix& Fmatrix::mapYXZ() { i.set(0, 1, 0); _14_ = 0; j.set(1, 0, 0); _24_ = 0; k.set(0, 0, 1); _34_ = 0; c.set(0, 0, 0); _44_ = 1; return *this; }
Fmatrix& Fmatrix::mapYZX() { i.set(0, 1, 0); _14_ = 0; j.set(0, 0, 1); _24_ = 0; k.set(1, 0, 0); _34_ = 0; c.set(0, 0, 0); _44_ = 1; return *this; }
Fmatrix& Fmatrix::mapZXY() { i.set(0, 0, 1); _14_ = 0; j.set(1, 0, 0); _24_ = 0; k.set(0, 1, 0); _34_ = 0; c.set(0, 0, 0); _44_ = 1; return *this; }
Fmatrix& Fmatrix::mapZYX() { i.set(0, 0, 1); _14_ = 0; j.set(0, 1, 0); _24_ = 0; k.set(1, 0, 0); _34_ = 0; c.set(0, 0, 0); _44_ = 1; return *this; }

Fmatrix& Fmatrix::mul(const Fmatrix& A, float v)
{
	i.x = A.i.x * v;
	i.y = A.i.y * v;
	i.z = A.i.z * v;
	_14_ = A._14_ * v;
	j.x = A.j.x * v;
	j.y = A.j.y * v;
	j.z = A.j.z * v;
	_24_ = A._24_ * v;
	k.x = A.k.x * v;
	k.y = A.k.y * v;
	k.z = A.k.z * v;
	_34_ = A._34_ * v;
	c.x = A.c.x * v;
	c.y = A.c.y * v;
	c.z = A.c.z * v;
	_44_ = A._44_ * v;
	return *this;
}

Fmatrix& Fmatrix::mul(float v)
{
	i.x *= v;
	i.y *= v;
	i.z *= v;
	_14_ *= v;
	j.x *= v;
	j.y *= v;
	j.z *= v;
	_24_ *= v;
	k.x *= v;
	k.y *= v;
	k.z *= v;
	_34_ *= v;
	c.x *= v;
	c.y *= v;
	c.z *= v;
	_44_ *= v;
	return *this;
}

Fmatrix& Fmatrix::div(const Fmatrix& A, float v)
{
	VERIFY(_abs(v) > 0.000001f);
	return mul(A, 1.0f / v);
}

Fmatrix& Fmatrix::div(float v)
{
	VERIFY(_abs(v) > 0.000001f);
	return mul(1.0f / v);
}

Fmatrix& Fmatrix::setHPB(float h, float p, float b)
{
	float _ch, _cp, _cb, _sh, _sp, _sb, _cc, _cs, _sc, _ss;

	_sh = _sin(h);
	_ch = _cos(h);
	_sp = _sin(p);
	_cp = _cos(p);
	_sb = _sin(b);
	_cb = _cos(b);
	_cc = _ch*_cb;
	_cs = _ch*_sb;
	_sc = _sh*_cb;
	_ss = _sh*_sb;

	i.set(_cc - _sp*_ss, -_cp*_sb, _sp*_cs + _sc);
	_14_ = 0;
	j.set(_sp*_sc + _cs, _cp*_cb, _ss - _sp*_cc);
	_24_ = 0;
	k.set(-_cp*_sh, _sp, _cp*_ch);
	_34_ = 0;
	c.set(0, 0, 0);
	_44_ = 1;
	return *this;
}

void Fmatrix::getHPB(float& h, float& p, float& b) const
{
	float cy = _sqrt(j.y*j.y + i.y*i.y);
	if (cy > 16.0f * type_epsilon<float>)
	{
		h = -atan2(k.x, k.z);
		p = -atan2(-k.y, cy);
		b = -atan2(i.y, j.y);
	}
	else
	{
		h = -atan2(-i.z, i.x);
		p = -atan2(-k.y, cy);
		b = 0;
	}
}
