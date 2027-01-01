#include "StdAfx.h"
#include "creature/ai/monsters/states/monster_state_hitted_moveout.h"
#include "creature/ai/monsters/ai_monster_defs.h"
#include "creature/ai/monsters/basemonster/base_monster.h"
#include "creature/ai/monsters/control_animation_base.h"
#include "creature/ai/monsters/control_manager.h"
#include "creature/ai/monsters/control_path_builder.h"
#include "creature/ai/monsters/control_path_builder_base.h"
#include "creature/ai/monsters/monster_hit_memory.h"
#include "creature/ai/monsters/monster_sound_defs.h"
#include "creature/detail_path_manager.h"
#include "object/GameObject.h"
#include "creature/movement_manager.h"
#include "xrCore/Tuning.h"

namespace
{
struct FearReturn
{
    Fvector2 cover;
    float cover_search, next_within, creeps_within, there_within;
    void Read(const Tuning::Section& in)
    {
        in(cover, "cover", 0.f, 10000.f);
        in(cover_search, "cover_search");
        in(next_within, "next_within");
        in(creeps_within, "creeps_within");
        in(there_within, "there_within");
    }
};
const Tuning::Table<FearReturn> g_fear_return{"engine_monster_fear_return"};
} // namespace

void CStateMonsterHittedMoveOut::initialize()
{
    inherited::initialize();
    select_target();
    object->path().prepare_builder();
}

void CStateMonsterHittedMoveOut::execute()
{
    if (object->control().path_builder().detail().time_path_built() > time_state_started)
    {
        if (object->control().path_builder().is_path_end(g_fear_return->next_within))
            select_target();
    }

    if (target.node != u32(-1))
        object->path().set_target_point(target.position, target.node);
    else
        object->path().set_target_point(object->HitMemory.get_last_hit_position());

    const float dist = object->HitMemory.get_last_hit_position().distance_to(object->Position());

    if (dist > g_fear_return->creeps_within)
        object->set_action(ACT_WALK_FWD);
    else
        object->set_action(ACT_STEAL);

    object->anim().accel_deactivate();
    object->anim().accel_set_braking(false);
    object->set_state_sound(MonsterSound::eMonsterSoundIdle);
}

bool CStateMonsterHittedMoveOut::check_completion()
{
    if (object->HitMemory.get_last_hit_time() > time_state_started)
        return true;

    const float dist = object->HitMemory.get_last_hit_position().distance_to(object->Position());
    if (dist < g_fear_return->there_within)
        return true;

    return false;
}

void CStateMonsterHittedMoveOut::select_target()
{
    const FearReturn& rules = *g_fear_return;
    if (!object->GetCoverCloseToPoint(object->HitMemory.get_last_hit_position(), rules.cover.x, rules.cover.y, 0.f,
            rules.cover_search, target.position, target.node))
    {
        target.node = u32(-1);
    }
}
