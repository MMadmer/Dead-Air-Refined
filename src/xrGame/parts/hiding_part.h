// Copyright (c) 2026 Grizzly
// Released under the MIT licence, see License.txt

#pragma once

#include "artefact_def.h"
#include "parts/object_parts.h"
#include "xrPhysics/PHUpdateObject.h"
#include "xrSound/Sound.h"
#include "xrEngine/Feel_Touch.h"

class CGameObject;

class CArtefact;
class CPatrolPath;

namespace Parts
{
// Keeps an artefact out of sight. A detector that comes near brings it out for a while; left alone, it gives itself away
// now and then to somebody far enough. While it is unseen it may be led along a path, in short hops.
class Hiding final : public ObjectPart, private CPHUpdateObject
{
    const ArtefactDef* m_def{};
    ref_sound m_sound;
    u32 m_changed{}; // ms: when it came out or hid last

    const CPatrolPath* m_path{};
    u32 m_aim{}; // the point of the path it hops to
    Fvector m_push{};
    float m_since_push{}; // s of the physics

    [[nodiscard]] CArtefact& artefact() const;
    void give_away(int ms = -1);

    void PhDataUpdate(float step) override;
    void PhTune(float) override {}

public:
    static constexpr pcstr part_name = "hiding";

    explicit Hiding(CGameObject& object) : ObjectPart(object) {}

    void load(pcstr section) override;
    void leaving() override { stray(); }
    void think(u32 dt) override;

    void show(bool seen);
    // `push`: the acceleration of a hop along each axis, m/s2.
    void follow(pcstr path, u32 from, const Fvector& push);
    // Off the path: somebody took it.
    void stray();
};
} // namespace Parts
