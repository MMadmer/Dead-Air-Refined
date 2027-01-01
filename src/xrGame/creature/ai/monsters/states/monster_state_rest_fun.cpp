#include "StdAfx.h"
#include "creature/ai/monsters/states/monster_state_rest_fun.h"
#include "xrPhysics/PhysicsShell.h"
#include "creature/ai/monsters/ai_monster_defs.h"
#include "creature/ai/monsters/ai_monster_shared_data.h"
#include "creature/ai/monsters/basemonster/base_monster.h"
#include "creature/ai/monsters/control_animation_base.h"
#include "creature/ai/monsters/control_path_builder_base.h"
#include "creature/ai/monsters/monster_corpse_manager.h"
#include "creature/ai/monsters/monster_home.h"
#include "creature/ai/monsters/monster_sound_defs.h"
#include "object/entity_alive.h"
#include "object/GameObject.h"
#include "object/PhysicsShellHolder.h"
#include "xrCore/Tuning.h"

namespace
{
struct PlayWithBody
{
    float runs_past;
    u32 rebuild;
    float rebuild_metre, way_end, reach_slack;
    u32 pause;
    float push, push_up;
    u32 lasts;
    void Read(const Tuning::Section& in)
    {
        in(runs_past, "runs_past");
        in(rebuild, "rebuild");
        in(rebuild_metre, "rebuild_metre");
        in(way_end, "way_end");
        in(reach_slack, "reach_slack");
        in(pause, "pause");
        in(push, "push");
        in(push_up, "push_up");
        in(lasts, "lasts");
    }
};
const Tuning::Table<PlayWithBody> g_play_with_body{"engine_monster_rest_play"};
} // namespace

void CStateMonsterRestFun::initialize()
{
    inherited::initialize();

    time_last_hit = 0;
}

void CStateMonsterRestFun::execute()
{
    const PlayWithBody& rules = *g_play_with_body;
    Fvector point;
    Fvector dir;

    dir.sub(object->CorpseMan.get_corpse_position(), object->Position());
    float dist = dir.magnitude();
    dir.normalize();
    point.mad(object->CorpseMan.get_corpse_position(), dir, rules.runs_past);

    object->set_action(ACT_RUN);
    object->path().set_target_point(point);
    object->path().set_rebuild_time(rules.rebuild + u32(rules.rebuild_metre * dist));
    object->path().set_use_covers(false);
    object->path().set_distance_to_end(rules.way_end);
    object->anim().accel_activate(eAT_Calm);
    object->anim().accel_set_braking(false);

    object->set_state_sound(MonsterSound::eMonsterSoundIdle);

    if ((dist < object->db().m_fDistToCorpse + rules.reach_slack) &&
        (time_last_hit + rules.pause < Device.dwTimeGlobal))
    {
        CEntityAlive* corpse = const_cast<CEntityAlive*>(object->CorpseMan.get_corpse());
        CPhysicsShellHolder* target = smart_cast<CPhysicsShellHolder*>(corpse);

        if (target && target->m_pPhysicsShell)
        {
            Fvector dir;
            dir.add(Fvector().sub(target->Position(), object->Position()), object->Direction());

            float h, p;
            dir.getHP(h, p);
            dir.setHP(h, p + rules.push_up * PI / 180);
            dir.normalize();

            for (u32 i = 0; i < target->m_pPhysicsShell->get_ElementsNumber(); i++)
            {
                target->m_pPhysicsShell->get_ElementByStoreOrder((u16)i)->applyImpulse(dir, rules.push *
                        target->m_pPhysicsShell->getMass() / target->m_pPhysicsShell->get_ElementsNumber());
            }

            time_last_hit = Device.dwTimeGlobal;
        }
    }
}

bool CStateMonsterRestFun::check_start_conditions()
{
    return ((object->CorpseMan.get_corpse() != nullptr) && object->Home->at_home(object->CorpseMan.get_corpse()->Position()));
}

bool CStateMonsterRestFun::check_completion()
{
    if (!object->CorpseMan.get_corpse())
        return true;
    if (time_state_started + g_play_with_body->lasts < Device.dwTimeGlobal)
        return true;
    return false;
}
