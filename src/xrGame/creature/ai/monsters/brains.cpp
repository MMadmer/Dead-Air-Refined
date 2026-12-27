// Copyright (c) 2026 Grizzly
// Released under the MIT licence, see License.txt
#include "StdAfx.h"

#include "creature/ai/monsters/brains.h"
#include "creature/ai/monsters/brain_rows.h"
#include "creature/ai/monsters/basemonster/base_monster.h"
#include "creature/ai/monsters/bloodsucker/bloodsucker_brain.h"
#include "creature/ai/monsters/burer/burer_state_attack.h"
#include "creature/ai/monsters/chimera/chimera_attack_state.h"
#include "creature/ai/monsters/controller/controller_state_attack.h"
#include "creature/ai/monsters/creature_kind.h"
#include "creature/ai/monsters/dog/dog_brain.h"
#include "creature/ai/monsters/parts/pack_scenes.h"
#include "creature/ai/monsters/parts/phantoms.h"
#include "creature/ai/monsters/parts/vampirism.h"
#include "creature/ai/monsters/poltergeist/poltergeist_state_attack_hidden.h"
#include "creature/ai/monsters/poltergeist/poltergeist_state_rest.h"
#include "creature/ai/monsters/pseudodog/psy_dog_brain.h"
#include "creature/ai/monsters/states/monster_state_attack.h"
#include "creature/ai/monsters/states/monster_state_attack_camp.h"
#include "creature/ai/monsters/states/monster_state_attack_melee.h"
#include "creature/ai/monsters/states/monster_state_attack_on_run.h"
#include "creature/ai/monsters/states/monster_state_attack_run_attack.h"
#include "creature/ai/monsters/states/monster_state_controlled.h"
#include "creature/ai/monsters/states/monster_state_eat.h"
#include "creature/ai/monsters/states/monster_state_find_enemy.h"
#include "creature/ai/monsters/states/monster_state_hear_danger_sound.h"
#include "creature/ai/monsters/states/monster_state_hear_int_sound.h"
#include "creature/ai/monsters/states/monster_state_hitted.h"
#include "creature/ai/monsters/states/monster_state_home_point_attack.h"
#include "creature/ai/monsters/states/monster_state_panic.h"
#include "creature/ai/monsters/states/monster_state_raise_head.h"
#include "creature/ai/monsters/states/monster_state_rest.h"
#include "creature/ai/monsters/states/monster_state_steal.h"
#include "creature/ai/monsters/states/state_hide_from_point.h"
#include "creature/ai/monsters/zombie/zombie_state_attack_run.h"
#include "creature/ai/monsters/creature_moves.h"
#include "creature/ai/monsters/monster_brain.h"
#include "creature/ai/monsters/state_defs.h"
#include "creature/ai/monsters/state_tree.h"
#include "object/GameObject.h"

namespace Brains
{
std::span<const StateNode> controlled_states()
{
    static constexpr StateNode nodes[] = {
        state_node<CStateMonsterRest>(eStateRest),
        state_node<CStateMonsterPanic>(eStatePanic),
        state_node<CStateMonsterAttack>(eStateAttack),
        state_node<CStateMonsterEat>(eStateEat),
        state_node<CStateMonsterHearInterestingSound>(eStateHearInterestingSound),
        state_node<CStateMonsterHearDangerousSound>(eStateHearDangerousSound),
        state_node<CStateMonsterHitted>(eStateHitted),
        state_node<CStateMonsterRaiseHead>(eStateRaiseHead),
        // the last one: common_states() leaves it out
        state_node<CStateMonsterControlled>(eStateControlled),
    };
    return nodes;
}

std::span<const StateNode> common_states()
{
    const std::span<const StateNode> states = controlled_states();
    return states.first(states.size() - 1);
}

namespace
{
std::span<const StateNode> burer_states()
{
    static constexpr StateNode nodes[] = {
        state_node<CStateMonsterRest>(eStateRest),
        state_node<CStateMonsterPanic>(eStatePanic),
        state_node<CStateBurerAttack>(eStateAttack),
        state_node<CStateMonsterEat>(eStateEat),
        state_node<CStateMonsterHearInterestingSound>(eStateHearInterestingSound),
        state_node<CStateMonsterHearDangerousSound>(eStateHearDangerousSound),
        state_node<CStateMonsterHitted>(eStateHitted),
    };
    return nodes;
}

std::span<const StateNode> controller_states()
{
    static constexpr StateNode nodes[] = {
        state_node<CStateMonsterRest>(eStateRest),
        state_node<CStateMonsterPanic>(eStatePanic),
        state_node<CStateControllerAttack>(eStateAttack),
        state_node<CStateMonsterEat>(eStateEat),
        state_node<CStateMonsterHearInterestingSound>(eStateHearInterestingSound),
        state_node<CStateMonsterHearDangerousSound>(eStateHearDangerousSound),
        state_node<CStateMonsterHitted>(eStateHitted),
    };
    return nodes;
}

std::span<const StateNode> chimera_states()
{
    static constexpr StateNode nodes[] = {
        state_node<CStateMonsterRest>(eStateRest),
        state_node<CStateMonsterPanic>(eStatePanic),
        state_node<ChimeraAttackState>(eStateAttack),
        state_node<CStateMonsterEat>(eStateEat),
        state_node<CStateMonsterHearInterestingSound>(eStateHearInterestingSound),
        state_node<CStateMonsterHearDangerousSound>(eStateHearDangerousSound),
    };
    return nodes;
}

std::span<const StateNode> poltergeist_states()
{
    static constexpr StateNode nodes[] = {
        state_node<CPoltergeistStateRest>(eStateRest),
        state_node<CStateMonsterEat>(eStateEat),
        state_node<CStatePoltergeistAttackHidden>(eStateAttack_AttackHidden),
        state_node<CStateMonsterPanic>(eStatePanic),
    };
    return nodes;
}

std::span<const StateNode> zombie_attack_states()
{
    static constexpr StateNode nodes[] = {
        state_node<CStateZombieAttackRun>(eStateAttack_Run),
        state_node<CStateMonsterAttackMelee>(eStateAttack_Melee),
        state_node<CStateMonsterAttackRunAttack>(eStateAttack_RunAttack),
        state_node<CStateMonsterAttackOnRun>(eStateAttack_Attack_On_Run),
        state_node<CStateMonsterHideFromPoint>(eStateAttack_RunAway),
        state_node<CStateMonsterFindEnemy>(eStateAttack_FindEnemy),
        state_node<CStateMonsterSteal>(eStateAttack_Steal),
        state_node<CStateMonsterAttackCamp>(eStateAttackCamp),
        state_node<CStateMonsterAttackMoveToHomePoint>(eStateAttack_MoveToHomePoint),
    };
    return nodes;
}

std::span<const StateNode> zombie_states()
{
    static constexpr StateNode nodes[] = {
        state_node<CStateMonsterRest>(eStateRest),
        state_node<CStateMonsterAttack>(eStateAttack, zombie_attack_states),
        state_node<CStateMonsterEat>(eStateEat),
        state_node<CStateMonsterHearInterestingSound>(eStateHearInterestingSound),
        state_node<CStateMonsterControlled>(eStateControlled),
    };
    return nodes;
}

const BrainKind plain_minds[] = {
    {"boar", controlled_states, BrainRows::boar, false, BrainRows::round_of_day},
    {"burer", burer_states, BrainRows::burer, false, BrainRows::round_of_night},
    {"cat", common_states, BrainRows::cat, false, BrainRows::round_of_night},
    {"chimera", chimera_states, BrainRows::chimera, true, BrainRows::round_of_night},
    {"controller", controller_states, BrainRows::controller},
    {"flesh", controlled_states, BrainRows::flesh, false, BrainRows::round_of_day},
    {"fracture", common_states, BrainRows::fracture},
    {"poltergeist", poltergeist_states, BrainRows::poltergeist},
    {"pseudodog", common_states, BrainRows::pseudodog, false, BrainRows::round_of_day},
    {"pseudogigant", controlled_states, BrainRows::boar, false, BrainRows::round_of_day},
    {"snork", common_states, BrainRows::cat, false, BrainRows::round_of_day},
    {"tushkano", controlled_states, BrainRows::tushkano, false, BrainRows::round_of_night},
    {"zombie", zombie_states, BrainRows::zombie},
};
constexpr std::string_view plainest = "cat";

struct OwnMind
{
    std::string_view name;
    // Nothing for a creature that cannot have it.
    CMonsterBrain* (*make)(CBaseMonster& monster);
};

CMonsterBrain* bloodsucker_brain(CBaseMonster& monster)
{
    return monster.part<Vampirism>() ? xr_new<CBloodsuckerBrain>(&monster) : nullptr;
}

CMonsterBrain* dog_brain(CBaseMonster& monster)
{
    PackScenes* const scenes = monster.part<PackScenes>();
    return scenes ? xr_new<CDogBrain>(&monster, *scenes) : nullptr;
}

CMonsterBrain* psy_dog_brain(CBaseMonster& monster)
{
    const Phantoms* const phantoms = monster.part<Phantoms>();
    return phantoms ? xr_new<CPsyDogBrain>(&monster, *phantoms) : nullptr;
}

constexpr OwnMind own_minds[] = {
    {"bloodsucker", bloodsucker_brain},
    {"dog", dog_brain},
    {"psy_dog", psy_dog_brain},
};
} // namespace

bool known(std::string_view mind)
{
    return std::ranges::find(plain_minds, mind, &BrainKind::name) != std::end(plain_minds) ||
        std::ranges::find(own_minds, mind, &OwnMind::name) != std::end(own_minds);
}

xr_unique_ptr<CMonsterBrain> make(const shared_str& mind, CBaseMonster& monster)
{
    const pcstr name = mind.empty() ? "" : mind.c_str();
    const auto named = [name](const auto& some) { return some.name == std::string_view(name); };

    const auto own = std::ranges::find_if(own_minds, named);
    if (own != std::end(own_minds))
    {
        if (CMonsterBrain* const brain = own->make(monster))
            return xr_unique_ptr<CMonsterBrain>(brain);
    }

    auto plain = std::ranges::find_if(plain_minds, named);
    if (plain == std::end(plain_minds) || (plain->jumps && monster.kind().moves.jump.fly.empty()))
    {
        Msg("! [%s] mind = %s: the creature cannot have it", monster.cNameSect().c_str(), name);
        plain = std::ranges::find(plain_minds, plainest, &BrainKind::name);
    }
    return xr_make_unique<CMonsterBrain>(&monster, *plain);
}
} // namespace Brains
