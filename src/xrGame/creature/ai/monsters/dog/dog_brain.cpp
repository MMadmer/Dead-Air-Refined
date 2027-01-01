#include "StdAfx.h"
#include "creature/ai/monsters/dog/dog_brain.h"

#include "creature/ai/monsters/ai_monster_squad.h"
#include "creature/ai/monsters/ai_monster_squad_manager.h"
#include "creature/ai/monsters/basemonster/base_monster.h"
#include "creature/ai/monsters/brain_rows.h"
#include "creature/ai/monsters/group_states/group_state_attack.h"
#include "creature/ai/monsters/group_states/group_state_eat.h"
#include "creature/ai/monsters/group_states/group_state_hear_danger_sound.h"
#include "creature/ai/monsters/group_states/group_state_panic.h"
#include "creature/ai/monsters/group_states/group_state_rest.h"
#include "creature/ai/monsters/monster_home.h"
#include "creature/ai/monsters/parts/pack_scenes.h"
#include "creature/ai/monsters/states/monster_state_controlled.h"
#include "creature/ai/monsters/states/monster_state_hear_int_sound.h"
#include "creature/ai/monsters/states/monster_state_hitted.h"
#include "object/CharacterPhysicsSupport.h"
#include "object/PHMovementControl.h"
#include "creature/ai/monsters/dog/dog_state.h"
#include "creature/ai/monsters/monster_corpse_manager.h"
#include "creature/ai/monsters/monster_enemy_manager.h"
#include "creature/ai/monsters/monster_hit_memory.h"
#include "creature/ai/monsters/skills.h"
#include "creature/ai/monsters/state.h"
#include "creature/ai/monsters/state_choice.h"
#include "creature/ai/monsters/state_defs.h"
#include "creature/ai/monsters/state_tree.h"
#include "object/entity_alive.h"
#include "object/GameObject.h"
#include "xrEngine/ObjectRef.h"
#include "xrCore/Tuning.h"

namespace
{
struct PackHome
{
    float guards_within;
    u32 hit_told_for;
    void Read(const Tuning::Section& in)
    {
        in(guards_within, "guards_within");
        in(hit_told_for, "hit_told_for");
    }
};
const Tuning::Table<PackHome> g_pack_home{"engine_pack_home"};
} // namespace

static std::span<const StateNode> dog_states()
{
    static constexpr StateNode nodes[] = {
        state_node<CStateGroupRest>(eStateRest),
        state_node<CStateGroupPanic>(eStatePanic),
        state_node<CStateGroupAttack>(eStateAttack),
        state_node<CStateGroupEat>(eStateEat),
        state_node<CStateMonsterHearInterestingSound>(eStateHearInterestingSound),
        state_node<CStateGroupHearDangerousSound>(eStateHearDangerousSound),
        state_node<CStateMonsterHitted>(eStateHitted),
        state_node<CStateMonsterControlled>(eStateControlled),
    };
    return nodes;
}

static const BrainKind dog_kind{"dog", dog_states, BrainRows::dog};

CDogState::CDogState(CBaseMonster* monster) : inherited(monster), scenes(*monster->part<PackScenes>()) {}

CDogBrain::CDogBrain(CBaseMonster* monster, PackScenes& scenes) : inherited(monster, dog_kind), m_scenes(scenes) {}

void CDogBrain::execute()
{
    weigh_enemy();
    inherited::execute();
}

// A dog attacks who comes to the home of its pack, or whom the pack is roused against.
void CDogBrain::weigh_enemy()
{
    m_engaged = false;
    if (!object->EnemyMan.get_enemy())
        return;

    const Fvector enemy_position = object->EnemyMan.known_position();
    if (CMonsterSquad* squad = monster_squad().get_squad(object))
    {
        if (object->Home->at_min_home(enemy_position) ||
            object->Position().distance_to(enemy_position) < g_pack_home->guards_within)
            squad->set_home_in_danger();
        m_engaged = squad->home_in_danger();
    }
    m_engaged = m_engaged || object->Home->at_mid_home(enemy_position);
}

bool CDogBrain::holds(const Skills::Condition& condition)
{
    switch (condition.word)
    {
    case Skills::Word::engaged: return m_engaged;
    case Skills::Word::busy: return m_scenes.playing();
    case Skills::Word::corpse: return object->CorpseMan.get_corpse() || object->EatedCorpse;
    default: return inherited::holds(condition);
    }
}

void CDogBrain::chosen(u32 state)
{
    if (state == eStateHitted)
    {
        if (current_substate == eStateHitted ||
            Device.dwTimeGlobal >= object->HitMemory.get_last_hit_time() + g_pack_home->hit_told_for)
            return;
        if (CMonsterSquad* squad = monster_squad().get_squad(object))
            squad->set_home_in_danger();
    }
    else if (state == eStateEat && !object->EatedCorpse)
    {
        object->EatedCorpse = object->CorpseMan.get_corpse();
        const_cast<CEntityAlive*>(object->EatedCorpse.get())->set_lock_corpse(true);
    }
}

void CDogBrain::entered()
{
    inherited::entered();

    if (m_scenes.playing())
        m_scenes.stop();

    if (prev_substate != eStateEat)
        return;
    CPHMovementControl* const movement = object->character_physics_support()->movement();
    if (movement->PHCapture())
        movement->PHReleaseObject();
}
