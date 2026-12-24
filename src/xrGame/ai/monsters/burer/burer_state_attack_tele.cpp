#include "StdAfx.h"
#include "ai/monsters/burer/burer_state_attack_tele.h"
#include "ai/monsters/state_monster.h"
#include "ai/monsters/burer/burer.h"
#include "Level.h"

#include <algorithm>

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
    m_end_tick = xr_current_time() + object->m_tele_max_time;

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

    object->face_enemy();
}

void CStateBurerAttackTele::deactivate()
{
    tele_objects.clear();
    // clear particles on active objects
    if (object->CTelekinesis::is_active())
    {
        for (u32 i = 0; i < object->CTelekinesis::get_objects_total_count(); i++)
        {
            CPhysicsShellHolder* cur_object = object->CTelekinesis::get_object_by_index(i)->get_object();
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

    for (u32 i = 0; i < object->CTelekinesis::get_objects_total_count(); ++i)
    {
        CPhysicsShellHolder* const cur_object = object->CTelekinesis::get_object_by_index(i)->get_object();
        if (!cur_object || !cur_object->m_pPhysicsShell || !cur_object->m_pPhysicsShell->isActive())
        {
            continue;
        }

        object->StopTeleObjectParticle(cur_object);
    }

    FireAllToEnemy();
    object->CTelekinesis::deactivate();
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
    return CheckTeleStart();
}

bool CStateBurerAttackTele::check_completion()
{
    const float dist = object->EnemyMan.known_position().distance_to(object->Position());

    if (dist < object->m_tele_min_distance)
    {
        return true;
    }

    if (dist > object->m_tele_max_distance)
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
    Level().ObjectSpace.GetNearest(tpObjects, pos, object->m_tele_find_radius, nullptr);

    for (u32 i = 0; i < tpObjects.size(); i++)
    {
        CPhysicsShellHolder* obj = smart_cast<CPhysicsShellHolder*>(tpObjects[i]);
        CCustomMonster* custom_monster = smart_cast<CCustomMonster*>(tpObjects[i]);
        CGrenade* grenade = smart_cast<CGrenade*>(tpObjects[i]);

        if (grenade || // grenades are handled by HandleGrenades function
            !obj || !obj->PPhysicsShell() || !obj->PPhysicsShell()->isActive() || custom_monster ||
            (obj->spawn_ini() && obj->spawn_ini()->section_exist("ph_heavy")) ||
            (obj->m_pPhysicsShell->getMass() < object->m_tele_object_min_mass) ||
            (obj->m_pPhysicsShell->getMass() > object->m_tele_object_max_mass) || (obj == object) ||
            object->CTelekinesis::is_active_object(obj) || !obj->m_pPhysicsShell->get_ApplyByGravity() ||
            is_quest_item(obj))
            continue;

        tele_objects.emplace_back(obj);
    }
}

void CStateBurerAttackTele::FindObjects()
{
    u32 res_size = tele_objects.size();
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
    if (!object->CTelekinesis::is_active())
    {
        return;
    }

    if (!object->EnemyMan.get_enemy())
    {
        return;
    }

    Fvector enemy_pos = get_head_position(const_cast<CEntityAlive*>(object->EnemyMan.get_enemy()));

    for (u32 i = 0; i < object->CTelekinesis::get_objects_total_count(); ++i)
    {
        CTelekineticObject* const tele_object = object->CTelekinesis::get_object_by_index(i);

        if (tele_object->get_state() != TS_Raise && tele_object->get_state() != TS_Keep)
            continue;

        CPhysicsShellHolder* const cur_object = tele_object->get_object();
        if (!cur_object)
            continue;

        float const dist_to_enemy = cur_object->Position().distance_to(enemy_pos);
        float const fire_time = dist_to_enemy / object->m_tele_fly_velocity;

        object->CTelekinesis::fire_t(cur_object, enemy_pos, fire_time);
    }

    object->sound().play(CBurer::eMonsterSoundTeleAttack);
}

void CStateBurerAttackTele::ExecuteTeleContinue()
{
    if (time_started + object->m_tele_time_to_hold > Device.dwTimeGlobal)
        return;

    if (!object->EnemyMan.see_enemy_now())
        return;

    CTelekineticObject* found = nullptr;

    for (u32 i = 0; i < object->CTelekinesis::get_objects_total_count(); ++i)
    {
        CTelekineticObject* const tele_object = object->CTelekinesis::get_object_by_index(i);

        if ((tele_object->get_state() == TS_Keep) && (tele_object->time_keep_started + 1500 < Device.dwTimeGlobal))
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
        if (!IsActiveObjects() || (time_started + MAX_TIME_CHECK_FAILURE < Device.dwTimeGlobal))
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

    float const dist_to_enemy = selected_object->Position().distance_to(enemy_pos);
    float const fire_time = dist_to_enemy / object->m_tele_fly_velocity;

    object->CTelekinesis::fire_t(selected_object, enemy_pos, fire_time);

    object->StopTeleObjectParticle(selected_object);
    object->sound().play(CBurer::eMonsterSoundTeleAttack);
}

bool CStateBurerAttackTele::IsActiveObjects()
{
    return (object->CTelekinesis::get_objects_count() > 0);
}

bool CStateBurerAttackTele::CheckTeleStart()
{
    if (IsActiveObjects())
        return false;

    const float dist = object->Position().distance_to(object->EnemyMan.known_position());
    if (dist < object->m_tele_min_distance)
        return false;
    if (dist > object->m_tele_max_distance)
        return false;

    FindObjects();

    if (tele_objects.empty())
        return false;

    return true;
}

void CStateBurerAttackTele::SelectObjects()
{
    erase_lost(tele_objects, std::identity{});
    const size_t max = std::min(tele_objects.size(), (size_t)object->m_tele_max_handled_objects);
    if (object->CTelekinesis::get_objects_count() > max)
        return;

    // The nearest to the enemy, equals by their ids.
    const Fvector enemy_position = object->EnemyMan.known_position();
    std::ranges::stable_sort(tele_objects, {},
        [&enemy_position](const ObjectRef<CPhysicsShellHolder>& it) { return enemy_position.distance_to(it->Position()); });

    for (u32 i = 0; i < max; ++i)
    {
        CPhysicsShellHolder* obj = tele_objects[i];

        float height = object->m_tele_object_height;

        if (object->m_monster_type == CBaseMonster::eMonsterTypeIndoor)
        {
            height *= 0.7f;
        }

        bool const rotate = object->m_monster_type != CBaseMonster::eMonsterTypeIndoor;

        CTelekineticObject* tele_obj =
            object->CTelekinesis::activate(obj, object->m_tele_raise_speed, height, 10000, rotate);

        tele_obj->set_sound(object->sound_tele_hold, object->sound_tele_throw);

        object->StartTeleObjectParticle(obj);
    }

    tele_objects.erase(tele_objects.begin(), tele_objects.begin() + max);
}

void CStateBurerAttackTele::OnGrenadeDestroyed(CGrenade* const grenade)
{
    object->CTelekinesis::remove_links(grenade);
}

void CStateBurerAttackTele::HandleGrenades()
{
    if (xr_current_time() < m_last_grenade_scan + 1000)
    {
        return;
    }

    m_nearest.clear();
    Level().ObjectSpace.GetNearest(m_nearest, object->Position(), object->m_tele_find_radius, nullptr);

    for (u32 i = 0; i < m_nearest.size(); ++i)
    {
        CGrenade* grenade = smart_cast<CGrenade*>(m_nearest[i]);

        if (!grenade || !grenade->PPhysicsShell() || !grenade->PPhysicsShell()->isActive() ||
            object->CTelekinesis::is_active_object(grenade) || !grenade->m_pPhysicsShell->get_ApplyByGravity())
        {
            continue;
        }

        grenade->set_destroy_callback(MakeDelegate<&CStateBurerAttackTele::OnGrenadeDestroyed>(this), object);

        float const height = 2.5f;
        bool const rotate = false;

        CTelekineticObject* tele_obj = object->CTelekinesis::activate(grenade, 3.f, height, 10000, rotate);
        tele_obj->set_sound(object->sound_tele_hold, object->sound_tele_throw);
        object->StartTeleObjectParticle(grenade);

        if (object->CTelekinesis::get_objects_count() >= object->m_tele_max_handled_objects + 1)
        {
            break;
        }
    }
}
