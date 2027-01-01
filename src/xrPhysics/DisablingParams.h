#pragma once

#include "xrCore/Tuning.h"

// fwd. decl.
class CInifile;

struct SOneDDOParams
{
    void Mul(float v);
    float velocity;
    float acceleration;
};

struct SAllDDOParams
{
    void Reset();
    void Load(CInifile* ini);
    SOneDDOParams translational;
    SOneDDOParams rotational;
    u16 L2frames;
};

// The limits of a body whose model has no [disable] of its own, and what the same is for all.
struct FreeBodiesRest
{
    SAllDDOParams usual;
    float wakes;
    Fvector2 still; // m/s and rad/s
    void Read(const Tuning::Section& in);
};
inline const Tuning::Table<FreeBodiesRest> g_free_bodies_rest{"engine_free_bodies_rest"};
