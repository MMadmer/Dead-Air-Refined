// Copyright (c) 2026 Grizzly
// Released under the MIT licence, see License.txt
//
// The creature takes over the monsters it meets as enemies: they join its team and follow it (the state Controlled),
// and whom they fight it knows as well. A monster can be taken when its kind is `controllable`.
#pragma once

#include "creature/ai/monsters/creature_part.h"

class CBaseMonster;

class MindControl final : public CreaturePart
{
    u32 m_most{};
    xr_vector<CBaseMonster*> m_servants;

public:
    using CreaturePart::CreaturePart;

    void load(pcstr section) override;
    void begin_think() override;
    void update() override;
    void on_destroy() override { free_all(); }
    void on_death() override { free_all(); }

    [[nodiscard]] const CBaseMonster& master() const { return body; }
    // The servant is dead or gone.
    void lose(const CBaseMonster& servant);

private:
    void free_all();
};
