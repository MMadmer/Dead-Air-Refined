// Copyright (c) 2026 Grizzly
// Released under the MIT licence, see License.txt
//
// A particle, the vector the actions are written in and the random numbers of one effect.
#pragma once

#include "xrCore/xrCore.h"

namespace particles
{
// `*` of two vectors is the dot product, `^` the cross product.
struct Vector : Fvector
{
    Vector() = default;
    Vector(float x_, float y_, float z_) { set(x_, y_, z_); }
    explicit Vector(const Fvector& v) : Fvector(v) {}

    float length2() const { return x * x + y * y + z * z; }
    float length() const { return _sqrt(length2()); }

    float operator*(const Vector& v) const { return x * v.x + y * v.y + z * v.z; }
    Vector operator^(const Vector& v) const { return {y * v.z - z * v.y, z * v.x - x * v.z, x * v.y - y * v.x}; }
    Vector operator+(const Vector& v) const { return {x + v.x, y + v.y, z + v.z}; }
    Vector operator-(const Vector& v) const { return {x - v.x, y - v.y, z - v.z}; }
    Vector operator*(float s) const { return {x * s, y * s, z * s}; }
    Vector operator/(float s) const { return *this * (1.f / s); }
    Vector& operator+=(const Vector& v) { return *this = *this + v; }
    Vector& operator-=(const Vector& v) { return *this = *this - v; }
    Vector& operator*=(float s) { return *this = *this * s; }
};

// How a particle looks at the end of a step. Two of them are what a frame between two steps is drawn from.
struct Look
{
    Vector pos;
    float rotation;
    Fvector2 size;
    u32 color;
    u16 frame; // of the flipbook, in 1/255 of a frame
    Vector vel;
};

struct Particle : Look
{
    enum : u16
    {
        plays_backward = 1 << 0,
    };

    u16 flags;
    float depth; // the third number of the size: only the bounds read it
    float age;
    Vector posB; // where the step began, or what CopyVertexB kept for Restore
    Look before;
};

// The random numbers of one effect, so that it plays the same whichever thread runs it. The signs of normally
// distributed numbers come from a sequence of their own.
class Sequence
{
    u32 m_values{1};
    u32 m_signs{1};

    static u32 next(u32& state)
    {
        state = state * 214013u + 2531011u;
        return state >> 16 & 0x7fff;
    }

public:
    Sequence() = default;
    Sequence(u32 values, u32 signs) : m_values(values), m_signs(signs) {}

    float unit() { return float(next(m_values)) / 32767.f; }
    u32 below(u32 count) { return count ? next(m_values) % count : 0; }

    // Normally distributed around zero.
    float normal(float sigma);
};
} // namespace particles
