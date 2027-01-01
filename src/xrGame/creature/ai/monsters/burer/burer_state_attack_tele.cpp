#include "StdAfx.h"
#include "creature/ai/monsters/burer/burer_state_attack_tele.h"
#include "creature/ai/monsters/parts/telekinesis_part.h"
#include "object/Level.h"

#include <algorithm>
#include "creature/ai/monsters/ai_monster_utils.h"
#include "creature/ai/monsters/basemonster/base_monster.h"
#include "creature/ai/monsters/control_animation_base.h"
#include "creature/ai/monsters/monster_enemy_manager.h"
#include "creature/ai/monsters/state.h"
#include "creature/ai/monsters/telekinesis.h"
#include "creature/ai/monsters/telekinetic_object.h"
#include "creature/CustomMonster.h"
#include "object/entity_alive.h"
#include "object/EntityCondition.h"
#include "object/GameObject.h"
#include "item/Grenade.h"
#include "item/inventory_item.h"
#include "object/PhysicsShellHolder.h"
#include "object/script_entity.h"
#include "xrCDB/xr_area.h"
#include "xrEngine/IGame_Level.h"
#include "xrCore/Tuning.h"

namespace
{
struct BurerTelekinesis
{
    u32 holds, gives_up_after;
    float indoor_height;
    u32 grenades_every;
    float grenades_raise, grenades_height;
    u32 grenades_more;
    void Read(const Tuning::Section& in)
    {
        in(holds, "holds");
        in(gives_up_after, "gives_up_after");
        in(indoor_height, "indoor_height");
        in(grenades_every, "grenades_every");
        in(grenades_raise, "grenades_raise");
        in(grenades_height, "grenades_height");
        in(grenades_more, "grenades_more");
    }
};
const Tuning::Table<BurerTelekinesis> g_burer_telekinesis{"engine_burer_telekinesis"};
} // namespace

CStateBurerAttackTele::CStateBurerAttackTele(CBaseMonster* monster)
    : inherited(monster), m_tele(monster->part<TelekinesisPart>())
{
}

void CStateBurerAttackTele::initialize()
{
    inherited::initialize();

    m_action = ACTION_TELE_STARTED;
    selected_object = nullptr;

    SelectObjects();

    time_started = 0;
    m_anim_end_tick = 0;
    m_last_grenade_scan = 0;
    m_initial_health = object->conditions().GetHealth();
    m_end_tick = xr_current_time() + m_tele->numbers().longest;

    object->set_script_capture(false);
}

void CStateBurerAttackTele::execute()
{
    HandleGrenades();

    switch (m_action)
    {
    case ACTION_TELE_STARTED:
        object->anim().set_override_animation(eAnimTelekinesis, 0);
        if (!time_started)
        {
            float const time = object->anim().get_animation_length(eAnimTelekinesis, 0);
            m_anim_end_tick = xr_current_time() + TTime(time * 1000);
            time_started = Device.dwTimeGlobal;
        }
        else
        {
            if (xr_current_time() > m_anim_end_tick)
            {
                m_action = ACTION_TELE_CONTINUE;
            }
        }
        break;

    case ACTION_TELE_CONTINUE:
        object->anim().set_override_animation(eAnimTelekinesis, 1);
        ExecuteTeleContinue();
        break;

    case ACTION_TELE_FIRE:
    {
        object->anim().set_override_animation(eAnimTeleFire, 0);
        ExecuteTeleFire();
        float const time = object->anim().get_animation_length(eAnimTeleFire, 0);
        m_anim_end_tick = xr_current_time() + TTime(time * 1000);
        m_action = ACTION_WAIT_FIRE_END;
        break;
    }

    case ACTION_WAIT_FIRE_END:
        object->anim().set_override_animation(eAnimTeleFire, 0);
        if (xr_current_time() > m_anim_end_tick)
        {
            if (IsActiveObjects())
            {
                m_action = ACTION_TELE_CONTINUE;
            }
            else
            {
                m_action = ACTION_COMPLETED;
            }
        }

    case ACTION_COMPLETED: break;
    }

    face_enemy();
}

void CStateBurerAttackTele::deactivate()
{
    tele_objects.clear();
    // clear particles on active objects
    if (m_tele->held.is_active())
    {
        for (u32 i = 0; i < m_tele->held.get_objects_total_count(); i++)
        {
            CPhysicsShellHolder* cur_object = m_tele->held.get_object_by_index(i)->get_object();
            if (!cur_object || !cur_object->m_pPhysicsShell || !cur_object->m_pPhysicsShell->isActive())
            {
                continue;
            }
            if (CGrenade* grenade = smart_cast<CGrenade*>(cur_object))
            {
                grenade->set_destroy_callback(nullptr, nullptr);
            }
        }
    }

    for (u32 i = 0; i < m_tele->held.get_objects_total_count(); ++i)
    {
        CPhysicsShellHolder* const cur_object = m_tele->held.get_object_by_index(i)->get_object();
        if (!cur_object || !cur_object->m_pPhysicsShell || !cur_object->m_pPhysicsShell->isActive())
        {
            continue;
        }

        m_tele->stop_glow(*cur_object);
    }

    FireAllToEnemy();
    m_tele->held.deactivate();
    object->set_script_capture(true);
}

void CStateBurerAttackTele::finalize()
{
    deactivate();
    inherited::finalize();
}

void CStateBurerAttackTele::critical_finalize()
{
    deactivate();
    inherited::critical_finalize();
}

bool CStateBurerAttackTele::check_start_conditions()
{
    return m_tele && CheckTeleStart();
}

bool CStateBurerAttackTele::check_completion()
{
    const float dist = object->EnemyMan.known_position().distance_to(object->Position());

    if (dist < m_tele->numbers().nearest)
    {
        return true;
    }

    if (dist > m_tele->numbers().farthest)
    {
        return true;
    }

    if (object->conditions().GetHealth() < m_initial_health)
    {
        return true;
    }

    if (xr_current_time() > m_end_tick)
    {
        return true;
    }

    if (m_action == ACTION_COMPLETED)
    {
        return true;
    }

    return false;
}

void CStateBurerAttackTele::FindFreeObjects(xr_vector<IGameObject*>& tpObjects, const Fvector& pos)
{
    Level().ObjectSpace.GetNearest(tpObjects, pos, m_tele->numbers().radius, nullptr);

    for (u32 i = 0; i < tpObjects.size(); i++)
    {
        CPhysicsShellHolder* obj = smart_cast<CPhysicsShellHolder*>(tpObjects[i]);
        CCustomMonster* custom_monster = smart_cast<CCustomMonster*>(tpObjects[i]);
        CGrenade* grenade = smart_cast<CGrenade*>(tpObjects[i]);

        if (grenade || // grenades are handled by HandleGrenades function
            !obj || !obj->PPhysicsShell() || !obj->PPhysicsShell()->isActive() || custom_monster ||
            (obj->spawn_ini() && obj->spawn_ini()->section_exist("ph_heavy")) ||
            (obj->m_pPhysicsShell->getMass() < m_tele->numbers().lightest) ||
            (obj->m_pPhysicsShell->getMass() > m_tele->numbers().heaviest) || (obj == object) ||
            m_tele->held.is_active_object(obj) || !obj->m_pPhysicsShell->get_ApplyByGravity() ||
            is_quest_item(obj))
            continue;

        tele_objects.emplace_back(obj);
    }
}

void CStateBurerAttackTele::FindObjects()
{
    const size_t res_size = tele_objects.size();
    tele_objects.clear();

    m_nearest.clear();
    m_nearest.reserve(res_size);
    FindFreeObjects(m_nearest, object->EnemyMan.known_position());

    FindFreeObjects(m_nearest, object->Position());

    const float dist = object->EnemyMan.known_position().distance_to(object->Position());
    Fvector dir;
    dir.sub(object->EnemyMan.known_position(), object->Position());
    dir.normalize();

    Fvector pos;
    pos.mad(object->Position(), dir, dist / 2.f);
    FindFreeObjects(m_nearest, pos);

    const auto id = [](const ObjectRef<CPhysicsShellHolder>& it) { return it.handle().id; };
    std::ranges::sort(tele_objects, {}, id);
    const auto rest = std::ranges::unique(tele_objects, {}, id);
    tele_objects.erase(rest.begin(), rest.end());
}

void CStateBurerAttackTele::FireAllToEnemy()
{
    if (!m_tele->held.is_active())
    {
        return;
    }

    if (!object->EnemyMan.get_enemy())
    {
        return;
    }

    Fvector enemy_pos = get_head_position(const_cast<CEntityAlive*>(object->EnemyMan.get_enemy()));

    for (u32 i = 0; i < m_tele->held.get_objects_total_count(); ++i)
    {
        CTelekineticObject* const tele_object = m_tele->held.get_object_by_index(i);

        if (tele_object->get_state() != TS_Raise && tele_object->get_state() != TS_Keep)
            continue;

        CPhysicsShellHolder* const cur_object = tele_object->get_object();
        if (!cur_object)
            continue;

        m_tele->throw_at(*cur_object, enemy_pos);
    }

    m_tele->shout();
}

void CStateBurerAttackTele::ExecuteTeleContinue()
{
    if (time_started + m_tele->numbers().hold > Device.dwTimeGlobal)
        return;

    if (!object->EnemyMan.see_enemy_now())
        return;

    CTelekineticObject* found = nullptr;

    for (u32 i = 0; i < m_tele->held.get_objects_total_count(); ++i)
    {
        CTelekineticObject* const tele_object = m_tele->held.get_object_by_index(i);

        if ((tele_object->get_state() == TS_Keep) &&
            (tele_object->time_keep_started + g_burer_telekinesis->holds < Device.dwTimeGlobal))
        {
            found = tele_object;
            break;
        }
    }

    if (found)
    {
        m_action = ACTION_TELE_FIRE;
        selected_object = found->get_object();
    }
    else
    {
        if (!IsActiveObjects() || (time_started + g_burer_telekinesis->gives_up_after < Device.dwTimeGlobal))
        {
            m_action = ACTION_COMPLETED;
        }
    }
}

void CStateBurerAttackTele::ExecuteTeleFire()
{
    if (!selected_object)
        return;

    Fvector enemy_pos = get_head_position(const_cast<CEntityAlive*>(object->EnemyMan.get_enemy()));

    m_tele->throw_at(*selected_object.get(), enemy_pos);
    m_tele->stop_glow(*selected_object.get());
    m_tele->shout();
}

bool CStateBurerAttackTele::IsActiveObjects()
{
    return (m_tele->held.get_objects_count() > 0);
}

bool CStateBurerAttackTele::CheckTeleStart()
{
    if (IsActiveObjects())
        return false;

    const float dist = object->Position().distance_to(object->EnemyMan.known_position());
    if (dist < m_tele->numbers().nearest)
        return false;
    if (dist > m_tele->numbers().farthest)
        return false;

    FindObjects();

    if (tele_objects.empty())
        return false;

    return true;
}

void CStateBurerAttackTele::SelectObjects()
{
    erase_lost(tele_objects, std::identity{});
    const size_t max = std::min(tele_objects.size(), (size_t)m_tele->numbers().most_objects);
    if (m_tele->held.get_objects_count() > max)
        return;

    // The nearest to the enemy, equals by their ids.
    const Fvector enemy_position = object->EnemyMan.known_position();
    std::ranges::stable_sort(tele_objects, {},
        [&enemy_position](const ObjectRef<CPhysicsShellHolder>& it) { return enemy_position.distance_to(it->Position()); });

    for (u32 i = 0; i < max; ++i)
    {
        CPhysicsShellHolder* obj = tele_objects[i];

        float height = m_tele->numbers().height;

        if (object->m_monster_type == CBaseMonster::eMonsterTypeIndoor)
        {
            height *= g_burer_telekinesis->indoor_height;
        }

        bool const rotate = object->m_monster_type != CBaseMonster::eMonsterTypeIndoor;

        m_tele->take(*obj, m_tele->numbers().raise_speed, height, rotate);
    }

    tele_objects.erase(tele_objects.begin(), tele_objects.begin() + max);
}

void CStateBurerAttackTele::OnGrenadeDestroyed(CGrenade* const grenade)
{
    m_tele->held.remove_links(grenade);
}

void CStateBurerAttackTele::HandleGrenades()
{
    if (xr_current_time() < m_last_grenade_scan + g_burer_telekinesis->grenades_every)
    {
        return;
    }

    m_nearest.clear();
    Level().ObjectSpace.GetNearest(m_nearest, object->Position(), m_tele->numbers().radius, nullptr);

    for (u32 i = 0; i < m_nearest.size(); ++i)
    {
        CGrenade* grenade = smart_cast<CGrenade*>(m_nearest[i]);

        if (!grenade || !grenade->PPhysicsShell() || !grenade->PPhysicsShell()->isActive() ||
            m_tele->held.is_active_object(grenade) || !grenade->m_pPhysicsShell->get_ApplyByGravity())
        {
            continue;
        }

        grenade->set_destroy_callback(MakeDelegate<&CStateBurerAttackTele::OnGrenadeDestroyed>(this), object);

        m_tele->take(*grenade, g_burer_telekinesis->grenades_raise, g_burer_telekinesis->grenades_height, false);

        if (m_tele->held.get_objects_count() >= m_tele->numbers().most_objects + g_burer_telekinesis->grenades_more)
        {
            break;
        }
    }
}
