// Copyright (c) 2026 Grizzly
// Released under the MIT licence, see License.txt
#include "StdAfx.h"

#include "monster_beliefs.h"

#include "Level.h"
#include "entity_alive.h"
#include "xrAICore/Navigation/ai_object_location.h"

namespace MonsterBeliefs
{
Perception::Estimate present(const CEntityAlive& creature, Perception::Source source)
{
    Perception::Estimate estimate;
    estimate.pos = creature.Position();
    estimate.t_observed = Device.dwTimeGlobal;
    estimate.target = creature.ID();
    estimate.source = source;
    estimate.confidence = 1.f;
    estimate.vertex = creature.ai_location().level_vertex_id();
    return estimate;
}

const CEntityAlive* creature(const Perception::Belief& belief)
{
    IGameObject* object = Level().Objects.net_Find(belief.e.target);
    return object && !object->getDestroy() ? object->cast_entity_alive() : nullptr;
}
} // namespace MonsterBeliefs
