// Copyright (c) 2026 Grizzly
// Released under the MIT licence, see License.txt

#pragma once

#include "xrCore/Animation/Limbs.h"

class CGameObject;

// What lies under a foot, by rays down from over its sole. The answer holds until the foot is elsewhere or its time is
// over, and goes with the object it is about.
class limb_ground
{
public:
    enum class Asks : u8
    {
        Passes, // a foot in the air: one ray under the toe
        Foresees, // where one will come down: under the toe, the heel and the side, for about that place
        Stands, // the same for where it is
    };

    // `foreseen`: the answer about the place it was to come down at serves when it came down there.
    const limbs::Contact& under(const limbs::Footing& foot, const Fvector& up, CGameObject& body, Asks asks,
        const limb_ground* foreseen = nullptr);

private:
    bool serves(const limbs::Footing& foot, const Fvector& up, Asks asks) const;
    bool follow_object();

    // What the last answer is of: the points, the up, the state of the ground and how long it holds.
    bool m_told{};
    Asks m_rays{Asks::Passes};
    Fvector m_asked[3]{};
    Fvector m_up{};
    u32 m_terrain{};
    float m_until{};
    limbs::Contact m_contact;
};
