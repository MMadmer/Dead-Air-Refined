// Copyright (c) 2026 Grizzly
// Released under the MIT licence, see License.txt

#pragma once

#include "xrEngine/Feel_Touch.h"

// The hands follow the view with a delay. What is kept is the way they are behind: it closes by a share of itself a
// second, and a turn of the view opens it. Solved for the whole step, the view turning evenly through it, so the hands
// go the same way at any frame rate.
class hud_lag
{
public:
    // From where the hands look to where the view does, both of length one, after a step of so many seconds.
    const Fvector& follow(const Fvector& view, float speed, float seconds);
    // The next view is met with no delay: nobody saw the ones between.
    void forget() { m_known = false; }

private:
    Fvector m_view{};
    Fvector m_behind{};
    bool m_known{};
};
