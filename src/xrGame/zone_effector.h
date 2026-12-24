#pragma once

#include "xrServerEntities/alife_space.h"
#include "xrEngine/ObjectRef.h"
class CActor;
class CPostprocessAnimatorLerp;

class CZoneEffector
{
    float r_min_perc;
    float r_max_perc;
    float m_factor;
    CPostprocessAnimatorLerp* m_pp_effector;
    shared_str m_pp_fname;

public:
    CZoneEffector();
    ~CZoneEffector();

    void Load(LPCSTR section);
    void Update(float dist, float radius, ALife::EHitType hit_type);
    void Stop();
    float GetFactor();

private:
    void Activate();
    void ActorGone(IGameObject*) { Stop(); }

    CActor* m_pActor;
    ObjectWatch m_actor_gone;

    // The type of its screen effector, its own among all zones and apart from the ids the game and the scripts give.
    const EEffectorPPType m_effector_type;
};
