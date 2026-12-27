// Copyright (c) 2026 Grizzly
// Released under the MIT licence, see License.txt
//
// A motion that leads a body ends on a mark, and the body does not begin where the motion does. It goes by the motion from
// where it stands and passes onto the way that ends on the mark by its own steps: the more it moves, the more of the
// difference it closes. In the pauses, while it stands, it does not slide.
#pragma once

#include "xrCore/xrCore.h"

#include <array>
#include <span>

class WayBend
{
public:
    static constexpr u32 most_pieces = 40;

    // Whether the motion, played from where the body stands, ends near enough to the mark to be bent to it.
    static bool reaches(const Fmatrix& ends, const Fmatrix& mark);

    // Between two moments of the motion, seconds: `speeds` are those of the body in it, metres a second, over equal pieces
    // of this time. False when the body moves too little for the difference to be hidden in it.
    bool set(float begins, float ends, std::span<const float> speeds);
    // The part of the difference that is closed: none of it as it begins, all of it from the end on.
    float closed(float seconds) const;
    float done_at() const { return m_ends; }

private:
    float m_begins{}, m_ends{};
    u32 m_count{};
    std::array<float, most_pieces> m_closed{}; // by the end of each piece
};
