// Copyright (c) 2026 Grizzly
// Released under the MIT licence, see License.txt
#pragma once

#include "xrCore/xrCore.h"

#include <optional>
#include "xrEngine/Feel_Touch.h"

// The places a driver goes by one after another, and which way he should look at each: towards the one after it, so that
// a corner is cut and not turned at.
class DriveCourse
{
public:
    static constexpr u32 NoPlace = u32(-1);

    struct Stop
    {
        Fvector place;
        u32 id; // for whoever put it there
    };

    void clear();
    void add(const Fvector& place, u32 id);
    // The way to look at the last place, when it matters.
    void look_there(const std::optional<Fvector>& ahead) { m_ahead_there = ahead; }

    [[nodiscard]] size_t left() const { return m_stops.size(); }
    [[nodiscard]] const Stop& stop(const size_t index) const { return m_stops[index]; }
    [[nodiscard]] Stop& stop(const size_t index) { return m_stops[index]; }
    [[nodiscard]] std::optional<Fvector> ahead_at(size_t index) const;

    // The first place is behind him, or he cannot get there.
    void pass(bool was_there);
    // The one he was at last.
    [[nodiscard]] u32 passed() const { return m_passed; }

private:
    xr_vector<Stop> m_stops; // a few
    std::optional<Fvector> m_behind;
    std::optional<Fvector> m_ahead_there;
    u32 m_passed{NoPlace};
};
