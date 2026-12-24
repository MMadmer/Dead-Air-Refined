// Copyright (c) 2026 Grizzly
// Released under the MIT licence, see License.txt

#pragma once

#include "SoundAcoustics.h"
#include "SoundPace.h"

#include "xrCommon/xr_vector.h"
#include "xrCore/_random.h"

class SoundGeometry;

// The ways that lead to the listener through rooms, doors and windows: a tree of points that grows from him, each in
// plain sight of the one before it. It grows a little at a time, goes along with him and loses what a door shuts off.
class SoundRoutes
{
public:
    struct Way
    {
        Fvector corner{}; // the last one, from where it is heard
        float length{};   // metres, of all of it
        SoundBands loss;  // of its bends, decibels
        bool found{};
    };

    void reset() { *this = {}; }
    void update(const SoundGeometry& geometry, const Fvector& listener, float dt);
    // From any thread, between two updates.
    [[nodiscard]] Way find(const SoundGeometry& geometry, const Fvector& listener, const Fvector& source) const;

    [[nodiscard]] u32 rays() const { return m_rays; }

private:
    // The first point is where the listener was when he last had gone a step.
    static constexpr u32 ROOT = 0;

    struct Point
    {
        Fvector at{};
        float length{}; // of the way from it to the listener
        u32 before{};   // towards him
        u32 bends{};
        u32 tries{}; // to go on from it
        bool leaf{}, gone{};
        bool left_behind{}; // by the listener: of no use when nothing hangs on it any more
    };

    Pcg32 m_random{ 0x526f757465 };
    xr_vector<Point> m_points;
    xr_vector<u32> m_order; // for finish(), kept for its memory
    u32 m_checked{}, m_state{}, m_to_check{}, m_to_grow{}, m_rays{};
    SoundPace m_checking, m_growing;
    float m_quiet{}; // seconds since the listener has gone a step or anything has moved

    void check(const SoundGeometry& geometry, u32 count);
    void grow(const SoundGeometry& geometry);
    void measure(u32 index);
    void finish();
};
