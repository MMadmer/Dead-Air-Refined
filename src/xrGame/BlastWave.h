// Copyright (c) 2026 Grizzly
// Released under the MIT licence, see License.txt
#pragma once

#include "combat/Blast.h"
#include "xrEngine/ObjectRef.h"
#include "xrCDB/xr_collide_defs.h"
#include "xrCommon/xr_vector.h"

#include <memory>
#include <utility>
#include "xrEngine/Feel_Touch.h"

class CPhysicsShellHolder;
class IGameObject;

// The box of an object as what explodes.
combat::BlastSource BlastFromBoxOf(IGameObject& object);

// The wave of one explosion: who stands in it, how much of it reaches him and where it scorches the level and things. It is
// gathered as the explosion begins, measured by a job beside that frame, and taken from the next frame on.
class CBlastWave
{
public:
    struct Victim
    {
        ObjectRef<CPhysicsShellHolder> object;
        combat::BlastBody body;
        float share;
    };

    // Reads what the marks of explosions look like.
    void Load();
    void Start(IGameObject& what_explodes, const combat::BlastSource& source, float radius);
    void Cancel();
    // The wave has been measured, and nothing of it is left to be taken.
    [[nodiscard]] bool Over() const
    {
        return m_measured && m_victims.empty() && m_scorched.empty() && m_scorched_things.empty();
    }

    // Hands over everybody the wave has reached and who is there still, the hardest struck first.
    template <class Strike>
    void Take(Strike&& strike)
    {
        if (!m_measured)
            return;
        for (const xr_vector<Victim> victims = std::exchange(m_victims, {}); const Victim& victim : victims)
            if (CPhysicsShellHolder* object = victim.object)
                strike(*object, victim);
    }
    // Scorches the things and the level, a few places a frame.
    void LeaveMarks();

private:
    struct Marks;
    struct Scorched
    {
        Fvector point;
        float distance;
        int triangle;
    };
    struct ScorchedThing
    {
        ObjectRef<CPhysicsShellHolder> object;
        Fvector way; // from the middle of the blast to it
    };

    std::shared_ptr<const Marks> m_marks;
    ObjectRef<IGameObject> m_exploding;
    combat::BlastSource m_source;
    float m_radius{};
    // Between Start and the job they are the job's.
    xr_vector<Victim> m_victims;
    xr_vector<Scorched> m_scorched;
    xr_vector<ScorchedThing> m_scorched_things;
    bool m_measured{};

    void Measure();
    void MeasureLevelMarks();
    void MeasureThingMarks();
};
