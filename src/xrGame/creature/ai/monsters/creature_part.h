// Copyright (c) 2026 Grizzly
// Released under the MIT licence, see License.txt
//
// What a creature does beyond its moves and its mind is a part of its own: a class that any creature may be given by a
// row of its kind (creature_traits.h). A part takes its numbers from the section of the creature. A new one is listed
// in creature_part.cpp.
#pragma once

#include "creature/ai/monsters/control_com_defs.h"

class CBaseMonster;
class CEntity;
class CEntityAlive;
class CSE_Abstract;
struct SHit;

class XR_NOVTABLE CreaturePart
{
protected:
    CBaseMonster& body;

public:
    explicit CreaturePart(CBaseMonster& body) : body(body) {}
    virtual ~CreaturePart() = default;

    virtual void load(pcstr /*section*/) {}
    // The model is there.
    virtual void reload() {}
    virtual void reinit() {}

    // It enters the level, and leaves it.
    virtual void on_spawn(const CSE_Abstract& /*server*/) {}
    virtual void on_destroy() {}

    // Whether the creature thinks at all, and what the part does before its mind and after it.
    virtual bool thinks() const { return true; }
    virtual void begin_think() {}
    virtual void think() {}
    // At every scheduled turn of the creature, led by a script or not.
    virtual void update() {}
    // Before the creature moves in a frame, and after it.
    virtual void begin_frame() {}
    virtual void update_frame() {}

    // Something strikes the creature, whether it takes the hit or not.
    virtual void begin_hit(const SHit& /*hit*/) {}
    // Whether a hit does the creature anything, and that it has taken it.
    virtual bool takes(const SHit& /*hit*/) { return true; }
    virtual void on_hit(const SHit& /*hit*/) {}
    // Whether a shot leaves its mark on the body.
    virtual bool shows_shots() const { return true; }
    // It is about to die, and it has died.
    virtual void begin_death() {}
    virtual void on_death() {}

    // Whether the creature takes the other for no enemy, whatever his team.
    virtual bool is_friend(const CEntityAlive& /*other*/) const { return false; }
    // Whether it comes at the enemy it has.
    virtual bool engages() const { return true; }

    // The creature strikes with such an impulse.
    virtual void on_blow(const CEntity* /*struck*/, float& /*impulse*/) {}
    // It has struck its enemy as it ran.
    virtual void on_run_hit() {}
    virtual void on_step() {}
    // The threat of the creature tells.
    virtual void on_threat() {}

    // Whether a move of the creature may begin, and that it has begun.
    virtual bool may_start(ControlCom::EControlType /*move*/) { return true; }
    virtual void on_start(ControlCom::EControlType /*move*/) {}

    // Whether the eyes of others find it, and whether there is a picture of it at all.
    virtual bool seen() const { return true; }
    virtual bool drawn() const { return true; }

protected:
    // The sound that a line of the creature's section names, at its head; none without the line.
    void add_sound(pcstr line, u32 priority, u32 channels, u32 id) const;
};

namespace CreatureParts
{
struct Kind
{
    std::string_view name;
    xr_unique_ptr<CreaturePart> (*make)(CBaseMonster& body);
};

std::span<const Kind> all();
const Kind* find(std::string_view name);
} // namespace CreatureParts
