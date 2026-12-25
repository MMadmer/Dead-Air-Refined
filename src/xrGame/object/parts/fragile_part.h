// Copyright (c) 2026 Grizzly
// Released under the MIT licence, see License.txt

#pragma once

#include "object/parts/object_parts.h"
#include "xrSound/Sound.h"

class CGameObject;
struct GameEvent;
struct SHit;

namespace Parts
{
// Breaks to pieces of a hit worth the name: `break_sound`, `break_particles`, and it is gone.
class Fragile final : public ObjectPart
{
    shared_str m_effect;
    ref_sound m_sound;
    bool m_broken{};

public:
    static constexpr pcstr part_name = "fragile";

    explicit Fragile(CGameObject& object) : ObjectPart(object) {}

    void load(pcstr section) override;
    void hit(SHit& hit) override;
    void event(const GameEvent& event) override;
};
} // namespace Parts
