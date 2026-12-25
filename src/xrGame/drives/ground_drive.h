// Copyright (c) 2026 Grizzly
// Released under the MIT licence, see License.txt
//
// Goes by the ways of the ground: the movement manager finds and keeps them, the drive carries the body along.
#pragma once

#include "creature_drive.h"

#include <atomic>
#include "xrEngine/Feel_Touch.h"

class XR_NOVTABLE GroundDrive : public CreatureDrive
{
    static constexpr u32 Nowhere = u32(-1);

    // The node no way of its own leads to, and until when it is not looked for again. The workers that find the ways of the
    // ground ask for it.
    std::atomic<u32> m_nowhere{Nowhere};
    u32 m_nowhere_until{};

protected:
    // For who is no character of the physics.
    void leave_physics();
    // For who finds its own way: it has looked for one to this node, and there is none. The ground knows of none either
    // for some seconds, and the creature hears of it.
    void leads_nowhere_to(u32 node);

public:
    using CreatureDrive::CreatureDrive;

    void reinit() override { m_nowhere = Nowhere; }
    void update() override;
    Fvector move(float dt) final;
    [[nodiscard]] bool leads_nowhere(const u32 node) const final { return node != Nowhere && node == m_nowhere; }

    // A frame along the line there is, at the speed the movement manager is asked for.
    virtual Fvector follow(float dt) = 0;
    // Whether a shut door and a mover that crosses the way stop it.
    [[nodiscard]] virtual bool held_up() const = 0;
};
