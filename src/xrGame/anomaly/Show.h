// Copyright (c) 2026 Grizzly
// Released under the MIT licence, see License.txt
#pragma once

#include "anomaly/Archetype.h"

#include "Common/Noncopyable.hpp"
#include "Include/xrRender/animation_motion.h"
#include "anomaly/Cycle.h"
#include "xrEngine/Feel_Touch.h"

class CGameObject;

namespace anomaly
{
// Of which phases the lasting emitters live now: those of an anomaly's own, unless it goes out slowly.
struct Living
{
    Phases air; // particles and sounds
    Phases lights;
    float strength{ 1.f }; // of the lights
};

// What the parts of a show know of their anomaly.
struct Stage
{
    explicit Stage(CGameObject& zone) : zone(zone) {}

    CGameObject& zone;
    bool fire{}; // It burns: its light flickers, the wind bends it, and what burned goes out by itself.
    bool wanders{};
    Fvector velocity{};
    float strength{ 1.f };
    MotionID rest, attack; // of its model
};

class LiveEmitter;

// How one anomaly is seen, heard and felt in the air: the emitters of its archetype, alive. A lasting one lives through
// its moments of the phases, the others are set off at theirs.
class Show final : Noncopyable
{
public:
    explicit Show(CGameObject& zone);
    ~Show();

    void set_fire() { m_stage.fire = true; }
    void set_wandering() { m_stage.wanders = true; }
    void set_motions(MotionID rest, MotionID attack);

    void begin(const Archetype& kind);
    void end();
    // `slice`: of the anomaly's phase; `dt`: ms since the last one.
    void run(const Slice& slice, const Living& living, const Steps& steps, u32 dt);

    // m from the camera, within which it is seen to change in every frame: the light of a fire is from far.
    float seen_from() const { return m_seen_from; }

private:
    Stage m_stage;
    std::shared_ptr<const EmitterList> m_said;
    xr_vector<std::unique_ptr<LiveEmitter>> m_live;
    Fvector m_place{}; // of the anomaly at the last run
    float m_seen_from{};
};

// Particles on a body, named for its size, by the anomaly they are of.
void mark(CGameObject& body, const shared_str& particles, u16 zone);
void unmark(CGameObject& body, const shared_str& particles);
} // namespace anomaly
