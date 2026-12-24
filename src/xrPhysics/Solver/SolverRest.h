// Copyright (c) 2026 Grizzly
// Released under the MIT licence, see License.txt

#pragma once

#include "xrPhysics/DisablingParams.h"

namespace Solver
{
// Tells whether a body has come to rest: by how far its place and its velocities went in the last step and, once in a
// window of steps, in the whole window, so that a body that trembles about one place rests and one that creeps does not.
class RestTest
{
public:
    explicit RestTest(const SAllDDOParams& limits);

    // The body moves, from here on.
    void restart(const Fmatrix& place, const Fvector& velocity, const Fvector& turning);
    // Once a step. True while the body rests.
    bool update(const Fmatrix& place, const Fvector& velocity, const Fvector& turning);

private:
    struct Track
    {
        SOneDDOParams limits;
        Fvector value{}, rate{}; // of the last step
        Fvector value_way{}, rate_way{}; // since the window began
    };
    struct Verdict
    {
        bool rests{true}; // every track is under its limits
        bool moves{}; // some track is well above them
        void judge(const Track& track, float value, float rate);
    };

    Track m_shift, m_turn;
    u16 m_window;
    u16 m_left;
    bool m_resting{};

    void take(const Verdict& verdict);
    void step(Track& track, const Fvector& value, const Fvector& rate, Verdict& verdict) const;
};
} // namespace Solver
