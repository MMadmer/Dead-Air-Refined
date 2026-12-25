// Copyright (c) 2026 Grizzly
// Released under the MIT licence, see License.txt
#pragma once

#include "creature/ai/monsters/creature_part.h"
#include "creature/ai/monsters/control_com_defs.h"

struct SHit;

class CreatureDrive;
class FlyDrive;

// What flies swerves out of the line of a shot. A creature with the drives `walk, fly` lives on the ground and takes wing
// for what lies far or where no way of the ground leads, and comes down at the end of its way.
class Wings final : public CreaturePart
{
    CreatureDrive* m_walk{};
    FlyDrive* m_fly{};
    float m_from{}; // m, to a place it flies to

public:
    using CreaturePart::CreaturePart;

    void load(pcstr section) override;
    void reinit() override;
    void update() override;
    void on_hit(const SHit& hit) override;
    bool may_start(ControlCom::EControlType move) override;

private:
    [[nodiscard]] bool flies() const;
    [[nodiscard]] float way_left() const;
};
