// Copyright (c) 2026 Grizzly
// Released under the MIT licence, see License.txt
#pragma once

#include <algorithm>

// A volume of the player's that scripts turn down for a time and give back. They name what they want to hear in the
// numbers of the player's own; he keeps his, and what he sets meanwhile is heard as soon as they let go. Never saved.
class VolumeHold
{
    float m_from{ -1.f }; // the player's number as the scripts know it: none yet
    float m_to{ -1.f };   // what they have turned it to

public:
    bool held() const { return m_to < m_from; }
    float share() const { return held() ? m_to / m_from : 1.f; }

    // What a script that asks for the volume is told.
    float tell(const float players)
    {
        if (!held())
            m_from = m_to = players;
        return m_to;
    }
    // The number a script was told before.
    bool told(const float number) const { return m_from >= 0.f && number == m_from; }

    void turn(const float players, const float to)
    {
        if (m_from < 0.f)
            m_from = players;
        m_to = to >= players ? m_from : std::max(to, 0.f);
    }
    void release() { m_from = m_to = -1.f; }
};

// A blackout of a scene lasts beside whatever else the scripts do with the volume.
struct HeldVolume
{
    VolumeHold scripts, scene;

    float share() const { return scripts.share() * scene.share(); }
    void release()
    {
        scripts.release();
        scene.release();
    }
};
