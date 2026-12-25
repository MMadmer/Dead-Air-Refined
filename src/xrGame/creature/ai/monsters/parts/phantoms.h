// Copyright (c) 2026 Grizzly
// Released under the MIT licence, see License.txt
//
// Copies of a creature that fight for it: while it has an enemy it sends one after another, as many as its section says,
// and they go with the enemy. The player's sight is troubled as long as he and they know of each other.
//
// A copy is a creature with the part Phantom.
#pragma once

#include "creature/ai/monsters/creature_part.h"
#include "xrEngine/ObjectRef.h"

class CBaseMonster;

class CActor;
class Phantom;
class PhantomAura;

class Phantoms final : public CreaturePart
{
    static constexpr u32 out = u32(-1);

    // When the copy of a slot was gone, or `out` while there is one.
    xr_vector<u32> m_slots;
    xr_vector<Phantom*> m_copies;
    pcstr m_copy{};
    size_t m_fewest{1};
    u32 m_pause{}; // ms

    pcstr m_picture{};
    ObjectRef<PhantomAura> m_aura; // in the cameras of the player, gone with him
    u32 m_seen_by_actor{};
    u32 m_saw_actor{};

public:
    using CreaturePart::CreaturePart;

    void load(pcstr section) override;
    void reinit() override;
    void think() override;
    void on_death() override;
    void on_destroy() override;

    // With fewer copies than that it keeps away from its enemy.
    [[nodiscard]] bool too_few() const { return m_copies.size() < m_fewest; }
    [[nodiscard]] CBaseMonster& master() const { return body; }

    void join(Phantom& copy);
    void leave(Phantom& copy);

private:
    bool send();
    void dismiss();

    void show_aura();
    void hide_aura();
    bool troubles(const CActor& actor);
};
