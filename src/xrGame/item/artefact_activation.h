// Copyright (c) 2026 Grizzly
// Released under the MIT licence, see License.txt
#pragma once

#include "base/artefact_def.h"
#include "object/light_fixture.h"
#include "xrPhysics/PHUpdateObject.h"
#include "xrSound/Sound.h"

class CArtefact;

// The way of an artefact to an anomaly: it leaves its owner, rises, hangs for a while and gives its place to the anomaly.
// What is seen and heard of each stage is said by its section.
class ArtefactActivation final : private CPHUpdateObject
{
public:
    ArtefactActivation(CArtefact& artefact, const ArtefactDef& def, u16 owner);

    void frame();

private:
    void begin_stage(u32 stage);
    void end();
    void spawn_anomaly() const;

    void PhDataUpdate(float step) override;
    void PhTune(float) override {}

    CArtefact& m_artefact;
    const ArtefactDef& m_def;
    const u16 m_owner;
    u32 m_stage{ArtefactDef::StageCount}; // this many: it is over
    float m_since{}; // s: when the stage began
    LightFixture m_light;
    ref_sound m_sound;
};
