// Copyright (c) 2026 Grizzly
// Released under the MIT licence, see License.txt
#include "StdAfx.h"

#include "creature/ai/monsters/monster_beliefs.h"

#include "object/entity_alive.h"
#include "xrAICore/Navigation/ai_object_location.h"
#include "xrEngine/ObjectRef.h"
#include "object/GameObject.h"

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
    IGameObject* object = g_objects.find(belief.object);
    return object && !object->getDestroy() ? object->cast_entity_alive() : nullptr;
}

const Perception::Belief* about(const Perception::Beliefs& beliefs, const u16 id)
{
    const Perception::Belief* held = beliefs.find(id);
    return held && g_objects.holds(held->object) ? held : nullptr;
}

void learn(Perception::Beliefs& beliefs, const CEntityAlive& creature, Perception::Estimate word)
{
    word.target = creature.ID();
    const Perception::Belief* held = about(beliefs, word.target);
    if (!held)
        beliefs.forget(word.target);
    // A mutant doubts nothing: the newest word counts. An estimate gets worse without end.
    const Perception::BeliefRules newest_wins{u32(-1), usual->reacquire, usual->age_growth, flt_max};
    beliefs.take(word, held && held->enemy, Device.dwTimeGlobal, Device.dwFrame, newest_wins);
    beliefs.find(word.target)->object = handle_of(&creature);
}
} // namespace MonsterBeliefs
