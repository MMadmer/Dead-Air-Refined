// Copyright (c) 2026 Grizzly
// Released under the MIT licence, see License.txt
//
// What a creature does beyond its moves and its mind is a part of its own: a class that any creature may be given by a
// row of its kind (creature_traits.h). A part takes its numbers from the section of the creature. A new one is listed
// in creature_part.cpp.
#pragma once

#include "control_com_defs.h"

class CBaseMonster;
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

    // As often as the creature thinks.
    virtual void update() {}
    virtual void update_frame() {}

    // The creature has taken the hit.
    virtual void on_hit(const SHit& /*hit*/) {}
    virtual void on_step() {}
    // The threat of the creature tells.
    virtual void on_threat() {}

    // Whether a move of the creature may begin, and that it has begun.
    virtual bool may_start(ControlCom::EControlType /*move*/) { return true; }
    virtual void on_start(ControlCom::EControlType /*move*/) {}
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
