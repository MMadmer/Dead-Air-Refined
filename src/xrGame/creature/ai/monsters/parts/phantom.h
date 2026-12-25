// Copyright (c) 2026 Grizzly
// Released under the MIT licence, see License.txt
//
// A copy of another creature (phantoms.h): it is not there until it faces the enemy of its master, appears with a leap,
// and is gone with the first hit of that enemy, too far from its master, or when he lets it go.
#pragma once

#include "creature/ai/monsters/ai_monster_defs.h"
#include "creature/ai/monsters/creature_part.h"

class CBaseMonster;
class CSE_Abstract;
struct SHit;

class Phantoms;

class Phantom final : public CreaturePart
{
    Phantoms* m_master{};
    u16 m_master_id{u16(-1)};
    bool m_appeared{};
    bool m_gone{};

    pcstr m_particles_appear{};
    pcstr m_particles_disappear{};
    bool m_shakes{};
    SAttackEffector m_shake;

public:
    using CreaturePart::CreaturePart;

    void load(pcstr section) override;
    void on_spawn(const CSE_Abstract& server) override;
    void on_destroy() override;
    void on_death() override;

    [[nodiscard]] bool thinks() const override { return !m_gone; }
    void think() override;
    bool takes(const SHit& hit) override;

    [[nodiscard]] CBaseMonster& monster() const { return body; }

    // Its master knows of it no more.
    void dismiss();

private:
    void find_master();
    void appear();
    void go();
};
