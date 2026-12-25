// Copyright (c) 2026 Grizzly
// Released under the MIT licence, see License.txt

#pragma once

#include "xrCore/Animation/Limbs.h"
#include "xrEngine/Feel_Touch.h"

class CGameObject;

// What lies under a foot: three rays down from over the toe, the heel and the side of the sole.
class limb_ground
{
public:
    const limbs::Contact& under(const limbs::Footing& foot, const Fvector& up, CGameObject& body);

private:
    // What the last answer is of: the points, the up and the state of the ground.
    Fvector m_asked[3]{};
    Fvector m_up{};
    u32 m_terrain{};
    limbs::Contact m_contact;
};
