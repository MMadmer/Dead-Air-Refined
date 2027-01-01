// Copyright (c) 2026 Grizzly
// Released under the MIT licence, see License.txt
#include "StdAfx.h"

#include "object/triggers/TriggerWorld.h"

#include <algorithm>
#include <bit>
#include <cstring>
#include <emmintrin.h>
#include <tuple>
#include <utility>
#include "Common/math/Volume.h"
#include "xrEngine/ObjectRef.h"
#include "xrCore/Tuning.h"

namespace
{
struct Triggers
{
    float longest_step, creep, roam;

    void Read(const Tuning::Section& in)
    {
        in(longest_step, "longest_step");
        in(creep, "creep", 0.f);
        in(roam, "roam", 0.f);
    }
};
const Tuning::Table<Triggers> g_triggers{"engine_triggers"};

Fbox box_round(const Fsphere& ball)
{
    const float reach = ball.R + g_triggers->creep;
    Fbox box;
    box.setb(ball.P, {reach, reach, reach});
    return box;
}

// All that a shape takes at a place, whichever way it is turned.
Fsphere ball_round(const Volume& shape, const Fmatrix& place)
{
    Fsphere ball = shape.ball();
    place.transform_tiny(ball.P);
    return ball;
}
} // namespace

// ---- One volume ----

TriggerVolume::~TriggerVolume() { stop_watching(); }

void TriggerVolume::stop_watching()
{
    m_visitors.clear();
    m_near.clear();
    if (m_world)
        std::exchange(m_world, nullptr)->forget(*this);
}

bool TriggerVolume::touches(const Fsphere& ball, const float spare) const
{
    return m_shape->touches({Volume::to_space_of(m_place, ball.P), ball.R + spare});
}

bool TriggerVolume::is_near(const Fsphere& ball) const
{
    return m_roams ? m_looked.P.distance_to(ball.P) <= m_looked.R + ball.R : touches(ball, g_triggers->creep);
}

bool TriggerVolume::crossed(const Fvector& from, const Fvector& to) const
{
    const Fvector start = Volume::to_space_of(m_place, from);
    Fvector way = Volume::to_space_of(m_place, to).sub(start);
    const float length = way.magnitude();
    if (length < EPS_L)
        return false;
    way.div(length);
    return std::ranges::any_of(m_shape->parts(), [&](const Volume::Part& part) {
        float range = length;
        bool from_within;
        return part.meets(start, way, range, from_within);
    });
}

bool TriggerVolume::holds(const IGameObject* thing) const { return std::ranges::find(m_visitors, thing) != m_visitors.end(); }

void TriggerVolume::gone(IGameObject* thing)
{
    if (m_visitors.remove(thing))
        left(thing);
}

// ---- The boxes of all of them ----

void TriggerWorld::Boxes::set(const size_t lane, const Fbox& box)
{
    for (int axis = 0; axis < 3; ++axis)
    {
        low[axis][lane] = box.vMin[axis];
        high[axis][lane] = box.vMax[axis];
    }
}

template <typename Function>
void TriggerWorld::each_in(const Fbox& reach, const Function& function) const
{
    for (size_t place = 0; place < m_boxes.size(); ++place)
    {
        const Boxes& boxes = m_boxes[place];
        __m128 apart = _mm_setzero_ps();
        for (int axis = 0; axis < 3; ++axis)
        {
            const __m128 above = _mm_cmpgt_ps(_mm_loadu_ps(boxes.low[axis]), _mm_set1_ps(reach.vMax[axis]));
            const __m128 below = _mm_cmplt_ps(_mm_loadu_ps(boxes.high[axis]), _mm_set1_ps(reach.vMin[axis]));
            apart = _mm_or_ps(apart, _mm_or_ps(above, below));
        }
        for (u32 lanes = ~u32(_mm_movemask_ps(apart)) & 0xf; lanes; lanes &= lanes - 1)
            if (const size_t lane = place * 4 + std::countr_zero(lanes); lane < m_volumes.size())
                function(*m_volumes[lane]);
    }
}

// ---- What is asked and said between two tellings ----

void TriggerWorld::look(TriggerVolume& volume, const u16 id, const Volume& shape, const Fmatrix& place)
{
    VERIFY(!volume.m_world || volume.m_world == this);
    Fsphere ball = ball_round(shape, place);
    const bool known = volume.m_world && volume.m_shape == &shape;
    if (known && (!std::memcmp(&volume.m_place, &place, sizeof(place)) ||
            (volume.m_roams && volume.m_looked.P.distance_to(ball.P) <= g_triggers->roam)))
    {
        volume.m_place = place;
        if (!volume.m_near.empty())
            m_looks.push_back({&volume, false});
        return;
    }

    if (!volume.m_world)
    {
        volume.m_world = this;
        volume.m_lane = m_volumes.size();
        m_volumes.push_back(&volume);
        m_boxes.resize((m_volumes.size() + 3) / 4);
    }
    volume.m_id = id;
    volume.m_shape = &shape;
    volume.m_place = place;
    volume.m_roams = known;
    ball.R += known ? g_triggers->creep + g_triggers->roam : g_triggers->creep;
    volume.m_looked = ball;

    Fbox box;
    box.invalidate();
    if (known)
        box = box_round(ball);
    else if (!shape.parts().empty())
        box.modify(shape.box(), place);
    m_boxes[volume.m_lane / 4].set(volume.m_lane % 4, box);
    m_looks.push_back({&volume, true});
}

void TriggerWorld::moved(const ObjectHandle thing, const Fsphere& from)
{
    if (thing && !m_volumes.empty())
        m_ways.push_back({thing, from});
}

void TriggerWorld::forget(TriggerVolume& volume)
{
    // The last one takes its lane.
    const size_t lane = volume.m_lane, last = m_volumes.size() - 1;
    if (lane != last)
    {
        m_volumes[lane] = m_volumes[last];
        m_volumes[lane]->m_lane = lane;
        for (int axis = 0; axis < 3; ++axis)
        {
            m_boxes[lane / 4].low[axis][lane % 4] = m_boxes[last / 4].low[axis][last % 4];
            m_boxes[lane / 4].high[axis][lane % 4] = m_boxes[last / 4].high[axis][last % 4];
        }
    }
    m_volumes.pop_back();
    m_boxes.resize((m_volumes.size() + 3) / 4);

    std::erase_if(m_looks, [&](const Look& look) { return look.volume == &volume; });
    for (Meeting& meeting : m_meetings)
        if (meeting.volume == &volume)
            meeting.volume = nullptr;
}

// ---- The telling ----

void TriggerWorld::settle()
{
    for (const Way& way : m_ways)
        follow(way);
    m_ways.clear();
    for (const auto& [volume, around] : m_looks)
        look_round(*volume, around);
    m_looks.clear();
    if (m_meetings.empty())
        return;

    // One that has passed, before the same two where they only met.
    std::ranges::sort(m_meetings, {}, [](const Meeting& met) {
        return std::tuple(met.id, met.thing.id, met.thing.generation, !met.passed);
    });
    const auto same = [](const Meeting& a, const Meeting& b) { return a.volume == b.volume && a.thing == b.thing; };
    const auto rest = std::ranges::unique(m_meetings, same);
    m_meetings.erase(rest.begin(), rest.end());

    for (size_t first = 0, last = 0; first < m_meetings.size(); first = last)
    {
        while (last < m_meetings.size() && m_meetings[last].id == m_meetings[first].id)
            ++last;
        tell(std::span<const Meeting>(m_meetings).subspan(first, last - first));
    }
    m_meetings.clear();
}

void TriggerWorld::follow(const Way& way)
{
    IGameObject* thing = g_objects.find(way.thing);
    if (!thing)
        return;

    Fsphere ball;
    const bool here = m_things.ball_of(thing, ball);
    const bool walked = here && way.from.P.distance_to(ball.P) <= g_triggers->longest_step;
    const auto meet = [&](TriggerVolume& volume) {
        const bool near_by = here && volume.is_near(ball);
        const bool passed = walked && !volume.touches(ball) && !volume.touches(way.from) &&
            volume.crossed(way.from.P, ball.P);
        if (near_by || passed || std::ranges::find(volume.m_near, way.thing) != volume.m_near.end())
            m_meetings.push_back({&volume, volume.m_id, way.thing, passed});
    };

    Fbox reach = box_round(way.from);
    if (walked)
        reach.merge(box_round(ball));
    each_in(reach, meet);
    if (here && !walked)
        each_in(box_round(ball), meet);
}

void TriggerWorld::look_round(TriggerVolume& volume, const bool around)
{
    Fsphere ball;
    if (around)
    {
        m_found.clear();
        m_things.around(volume.m_looked, m_found);
        for (const ObjectHandle found : m_found)
        {
            IGameObject* thing = g_objects.find(found);
            if (thing && m_things.ball_of(thing, ball) && volume.is_near(ball) &&
                std::ranges::find(volume.m_near, found) == volume.m_near.end())
                volume.m_near.push_back(found);
        }
    }
    for (const ObjectHandle known : volume.m_near)
    {
        IGameObject* thing = g_objects.find(known);
        const bool only_near = thing && m_things.ball_of(thing, ball) && volume.is_near(ball) && !volume.touches(ball) &&
            !volume.holds(thing);
        if (!only_near)
            m_meetings.push_back({&volume, volume.m_id, known, false});
    }
}

// All of them of one volume. Where a thing is by now is asked each time: who is told of one may move another.
void TriggerWorld::tell(const std::span<const Meeting> meetings)
{
    const auto touches = [this](const TriggerVolume& volume, IGameObject* thing) {
        Fsphere ball;
        return m_things.ball_of(thing, ball) && volume.touches(ball);
    };
    const auto is_near = [this](const TriggerVolume& volume, IGameObject* thing) {
        Fsphere ball;
        return m_things.ball_of(thing, ball) && volume.is_near(ball);
    };

    for (const Meeting& met : meetings)
    {
        IGameObject* thing = met.volume ? g_objects.find(met.thing) : nullptr;
        if (!thing)
            continue;
        TriggerVolume& volume = *met.volume;
        if (is_near(volume, thing) && std::ranges::find(volume.m_near, met.thing) == volume.m_near.end())
            volume.m_near.push_back(met.thing);
        if ((met.passed || touches(volume, thing)) && !volume.holds(thing) && volume.takes(thing))
        {
            volume.m_visitors.add(thing, met.thing, MakeDelegate<&TriggerVolume::gone>(&volume));
            volume.entered(thing);
        }
    }

    for (const Meeting& met : meetings)
    {
        if (!met.volume)
            continue;
        TriggerVolume& volume = *met.volume;
        IGameObject* thing = g_objects.find(met.thing);
        if (!thing || !is_near(volume, thing))
            std::erase(volume.m_near, met.thing);
        if (thing && volume.holds(thing) && !(touches(volume, thing) && volume.takes(thing)))
            volume.gone(thing);
    }
}
