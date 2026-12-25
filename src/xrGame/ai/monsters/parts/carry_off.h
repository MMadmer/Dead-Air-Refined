// Copyright (c) 2026 Grizzly
// Released under the MIT licence, see License.txt
#pragma once

#include "ai/monsters/creature_part.h"
#include "ai/monsters/control_com_defs.h"
#include "xrServerEntities/alife_space.h"
#include "xrEngine/Feel_Touch.h"

struct SHit;

class CBlend;
class CEntityAlive;

// Sent by a script, the creature takes a body in its jaws, and leaps away with it to where the script says. The mind
// that does it is "bloodsucker".
class CarryOff final : public CreaturePart
{
    ALife::_OBJECT_ID m_prey{ALife::_OBJECT_ID(-1)};
    shared_str m_held_by; // a bone
    Fvector m_target{};
    float m_factor{};

    bool m_sent{};
    bool m_to_leap{};

    bool m_passes_through{};
    bool m_unhurt{};

public:
    using CreaturePart::CreaturePart;

    void load(pcstr section) override;
    void reinit() override;
    void update_frame() override;

    bool may_start(ControlCom::EControlType move) override;
    bool takes(const SHit& /*hit*/) override { return !m_unhurt; }

    // Without a prey it does nothing but wait.
    void send(const CEntityAlive* prey, pcstr held_by, const Fvector& target, float factor);
    bool sent() const { return m_sent; }
    // It is still to leap.
    bool busy() const { return m_to_leap; }
    // Bodies do not stop it.
    void pass_through(bool passes) { m_passes_through = passes; }

    void drag();

private:
    // It has no leap of its own, and the one of this part is for scripts alone.
    bool lends_leap() const;
    void leap();
    static void on_seized(CBlend* blend);
};
