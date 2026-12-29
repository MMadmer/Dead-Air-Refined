// Copyright (c) 2026 Grizzly
// Released under the MIT licence, see License.txt
//
// The boxes of the character, one for each stance.
#pragma once

#include "object/PHMovementControl.h"
#include "player/PlayerMovement.h"

class CharacterBoxes final : public StanceBody
{
public:
    explicit CharacterBoxes(CPHMovementControl& control) : m_control(control) {}

    bool Take(Stance stance) override
    {
        if (stance != Stance::Upright)
            m_control.EnableCharacter();
        return m_control.ActivateBoxDynamic(u32(stance));
    }

    bool Fits(Stance stance) const { return m_control.HasRoomForBox(u32(stance)); }

    // Without asking for room where the body is now.
    void Put(Stance stance)
    {
        m_control.EnableCharacter();
        m_control.ActivateBox(u32(stance));
    }

    // The highest that fits under a ceiling.
    Stance Under(float headroom) const
    {
        for (const Stance stance : {Stance::Upright, Stance::Crouched})
        {
            const Fbox& box = m_control.Boxes()[u32(stance)];
            if (box.vMax.y - box.vMin.y <= headroom + EPS_L)
                return stance;
        }
        return Stance::Low;
    }

private:
    CPHMovementControl& m_control;
};
