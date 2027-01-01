// Copyright (c) 2026 Grizzly
// Released under the MIT licence, see License.txt

#include "stdafx.h"

#include "xrCore/Animation/Blends.h"
#include "Include/xrRender/animation_blend.h"
#include "xrCore/Threading/ScopeLock.hpp"

#include <atomic>
#include <memory>
#include <utility>

// The motions are copied one onto another, the count of the lives of a place never is.
struct BlendRef::Slot : CBlend
{
    std::atomic<u32> life{};
};

// The places are never freed, so a reference may always look whether its motion still lives there.
class BlendRef::Store
{
public:
    Slot* take()
    {
        ScopeLock lock(&m_lock);
        if (m_free.empty())
        {
            constexpr size_t count = 256;
            Slot* const more = m_blocks.emplace_back(std::make_unique<Slot[]>(count)).get();
            m_free.reserve(m_blocks.size() * count);
            for (size_t i = count; i-- > 0;)
                m_free.push_back(more + i);
        }
        Slot* const slot = m_free.back();
        m_free.pop_back();
        return slot;
    }

    void give_back(Slot* slot)
    {
        ScopeLock lock(&m_lock);
        m_free.push_back(slot);
    }

private:
    Lock m_lock;
    xr_vector<std::unique_ptr<Slot[]>> m_blocks;
    xr_vector<Slot*> m_free;
};

BlendRef::Store& BlendRef::store()
{
    static Store instance;
    return instance;
}

CBlend* BlendRef::get() const
{
    return m_slot && m_slot->life.load(std::memory_order_acquire) == m_life ? m_slot : nullptr;
}

BlendRef BlendRef::take()
{
    BlendRef taken;
    taken.m_slot = store().take();
    taken.m_life = taken.m_slot->life.load(std::memory_order_relaxed);
    static_cast<CBlend&>(*taken.m_slot) = CBlend{};
    return taken;
}

void BlendRef::give_back() const
{
    if (!get())
        return;
    m_slot->life.fetch_add(1, std::memory_order_release);
    store().give_back(m_slot);
}

bool CBlend::run(const float seconds)
{
    if (!playing)
        return false;
    const float way = seconds * speed;
    timeCurrent += way;

    const float last = timeTotal - (SAMPLE_SPF + EPS);
    const bool past_end = way > 0.f && timeCurrent > last;
    const bool past_begin = way <= 0.f && timeCurrent < 0.f;
    if (stop_at_end)
    {
        const bool at_end = past_end || past_begin;
        const float stands = past_end ? _max(last, 0.f) : past_begin ? 0.f : timeCurrent;
        if (at_end)
            rests += _min(_abs((timeCurrent - stands) / speed), seconds);
        else if (seconds > 0.f)
            rests = 0.f;
        timeCurrent = stands;
        return at_end;
    }
    if (past_begin)
        timeCurrent += timeTotal;
    if (past_end)
        timeCurrent -= last;
    VERIFY(timeCurrent >= 0.f);
    return false;
}

float CBlend::last() const { return _max(timeTotal - (SAMPLE_SPF + EPS), 0.f); }

void CBlend::go_back(const float seconds)
{
    if (playing)
        timeCurrent = clampr(timeCurrent - _max(seconds - rests, 0.f) * speed, 0.f, last());
    rests = _max(rests - seconds, 0.f);
    if (blend == eAccrue)
        blendAmount = _max(blendAmount - seconds * blendPower * blendAccrue, 0.f);
}

CBlend::Step CBlend::advance(const float seconds)
{
    const bool at_end = run(seconds);
    const float share = seconds * blendPower * (effect ? speed : 1.f);
    if (blend == eFalloff)
    {
        blendAmount = _max(blendAmount - share * blendFalloff, 0.f);
        return blendAmount > 0.f ? Step::Plays : Step::Gone;
    }
    blendAmount = _min(blendAmount + share * blendAccrue, blendPower);
    if (effect)
    {
        if (blendAmount >= blendPower)
            blend = eFalloff;
        return Step::Plays;
    }
    if (!at_end)
        return Step::Plays;
    if (fall_at_end)
    {
        blend = eFalloff;
        blendFalloff = AnimationBlend::RateFromTime(AnimationBlend::g_times->fall_at_end_time);
    }
    return std::exchange(stop_at_end_callback, false) ? Step::Ended : Step::Plays;
}
