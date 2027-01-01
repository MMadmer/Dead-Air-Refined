// Copyright (c) 2026 Grizzly
// Released under the MIT licence, see License.txt

#pragma once

#include "xrCommon/math_funcs.h"
#include "xrCore/Tuning.h"

struct CreaturePoseData
{
    u32 delay_ms;
    void Read(const Tuning::Section& in) { in(delay_ms, "delay_ms"); }
};
inline const Tuning::Table<CreaturePoseData> g_creature_pose{"engine_creature_pose"};

// The heading and the pitch a creature is drawn with. Its update turns it a few times a second, so a frame shows the
// turn a little behind, drawn out between two updates.
class CCreaturePose
{
    struct Sample
    {
        u32 time;
        float yaw;
        float pitch;
    };
    // The newest last. Two updates are 100 ms apart, a late frame brings a pair closer: three cover the delay.
    Sample m_samples[3]{};
    float m_yaw{};
    float m_pitch{};

public:
    void reset(u32 time, float yaw, float pitch)
    {
        m_samples[0] = m_samples[1] = {time - g_creature_pose->delay_ms, yaw, pitch};
        m_samples[2] = {time, yaw, pitch};
        show(yaw, pitch);
    }

    void add(u32 time, float yaw, float pitch)
    {
        m_samples[0] = m_samples[1];
        m_samples[1] = m_samples[2];
        m_samples[2] = {time, yaw, pitch};
    }

    // What a frame of this time shows.
    void update(u32 time)
    {
        const u32 shown = time - g_creature_pose->delay_ms;
        if (shown > m_samples[2].time)
        {
            show(m_samples[2].yaw, m_samples[2].pitch);
            return;
        }
        for (const Sample* to = &m_samples[2]; to != m_samples; --to)
        {
            const Sample& from = to[-1];
            if (from.time > shown || shown > to->time)
                continue;
            const u32 duration = to->time - from.time;
            const float factor = duration ? float(shown - from.time) / float(duration) : 1.f;
            show(angle_lerp(from.yaw, to->yaw, factor), angle_lerp(from.pitch, to->pitch, factor));
            return;
        }
    }

    // Shown until the next update.
    void show(float yaw, float pitch)
    {
        m_yaw = yaw;
        m_pitch = pitch;
    }

    float yaw() const { return m_yaw; }
    float pitch() const { return m_pitch; }
};
