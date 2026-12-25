// Copyright (c) 2026 Grizzly
// Released under the MIT licence, see License.txt
#pragma once

#include "ai/monsters/creature_part.h"
#include "xrEngine/Feel_Touch.h"

class CSE_Abstract;
struct SHit;

class CParticlesObject;
class HoverDrive;

// Nobody ever sees the creature alive. Particles and a sound of its own tell where it is, and particles come out of it
// at a wound and at its death. Its corpse is seen and lies on the ground, unless the kind says otherwise.
class Unseen final : public CreaturePart
{
    HoverDrive* m_hover{};

    shared_str m_haze;
    shared_str m_sparks;
    shared_str m_wound;
    shared_str m_end;

    CParticlesObject* m_haze_now{};
    CParticlesObject* m_sparks_now{};
    ref_sound m_voice;
    u32 m_wounded_frame{};

public:
    using CreaturePart::CreaturePart;

    void load(pcstr section) override;
    void reinit() override;
    void on_spawn(const CSE_Abstract& server) override;
    void on_destroy() override;

    void update() override;
    void update_frame() override;

    void begin_hit(const SHit& hit) override;
    void begin_death() override;
    void on_death() override;

private:
    // Where it stands, or what it hangs over.
    Fvector ground() const;
    void clear();
};
