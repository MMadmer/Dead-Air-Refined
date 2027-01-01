// Copyright (c) 2026 Grizzly
// Released under the MIT licence, see License.txt
#include "StdAfx.h"

#include "creature/seats/DriveCourse.h"
#include "xrCore/Tuning.h"

namespace
{
// configs\engine\seats.ltx
struct Courses
{
    float same_place, turns_back;

    void Read(const Tuning::Section& in)
    {
        in(same_place, "same_place", EPS);
        in(turns_back, "turns_back");
    }
};
const Tuning::Table<Courses> g_courses{"engine_seats_course"};

// The way over the ground from one place to another; none: one is over the other.
std::optional<Fvector> way_to(const Fvector& from, const Fvector& to)
{
    Fvector way{to.x - from.x, 0.f, to.z - from.z};
    const float length = way.magnitude();
    if (length < g_courses->same_place)
        return std::nullopt;
    return way.div(length);
}
} // namespace

void DriveCourse::clear()
{
    m_stops.clear();
    m_behind.reset();
    m_ahead_there.reset();
    m_passed = NoPlace;
}

void DriveCourse::add(const Fvector& place, const u32 id) { m_stops.push_back({place, id}); }

std::optional<Fvector> DriveCourse::ahead_at(const size_t index) const
{
    if (index + 1 >= m_stops.size())
        return m_ahead_there;
    const Fvector& here = m_stops[index].place;
    const std::optional<Fvector> on = way_to(here, m_stops[index + 1].place);
    const Fvector* const before = index ? &m_stops[index - 1].place : m_behind ? &*m_behind : nullptr;
    const std::optional<Fvector> in = before ? way_to(*before, here) : std::nullopt;
    if (!in || !on)
        return on;
    // Back where he came from he turns round as he likes.
    if (in->dotproduct(*on) < g_courses->turns_back)
        return std::nullopt;
    return Fvector().add(*in, *on).normalize();
}

void DriveCourse::pass(const bool was_there)
{
    if (was_there)
    {
        m_behind = m_stops.front().place;
        m_passed = m_stops.front().id;
    }
    m_stops.erase(m_stops.begin());
}
