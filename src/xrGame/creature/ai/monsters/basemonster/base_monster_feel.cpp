////////////////////////////////////////////////////////////////////////////
//	Module 		: base_monster_feel.cpp
//	Created 	: 26.05.2003
//  Modified 	: 26.05.2003
//	Author		: Serge Zhem
//	Description : Visibility and look for all the biting monsters
////////////////////////////////////////////////////////////////////////////

#include "pch_script.h"
#include "creature/ai/monsters/basemonster/base_monster.h"
#include "player/Actor.h"
#include "item/ActorEffector.h"
#include "creature/ai/monsters/ai_monster_effector.h"
#include "Include/xrRender/KinematicsAnimated.h"
#include "creature/sound_player.h"
#include "object/Level.h"
#include "xrScriptEngine/script_callback_ex.h"
#include "object/script_game_object.h"
#include "xrEngine/game_object_space.h"
#include "creature/ai/monsters/control_animation_base.h"
#include "creature/ai/monsters/creature_kind.h"
#include "xrUICore/Static/UIStatic.h"
#include "xrAICore/Navigation/ai_object_location.h"
#include "xrEngine/CameraBase.h"
#include "creature/ai/monsters/ai_monster_defs.h"
#include "creature/ai/monsters/ai_monster_shared_data.h"
#include "creature/ai/monsters/control_com_defs.h"
#include "creature/ai/monsters/control_manager.h"
#include "creature/ai/monsters/control_manager_custom.h"
#include "creature/ai/monsters/creature_part.h"
#include "creature/ai/monsters/creature_traits.h"
#include "creature/ai/monsters/monster_enemy_manager.h"
#include "creature/ai/monsters/monster_enemy_memory.h"
#include "creature/ai/monsters/monster_hit_memory.h"
#include "creature/ai/monsters/monster_morale.h"
#include "creature/ai/monsters/monster_sound_defs.h"
#include "creature/ai/monsters/monster_sound_memory.h"
#include "creature/ai/perception/beliefs.h"
#include "object/ai/perception/eye.h"
#include "item/CameraEffector.h"
#include "creature/CustomMonster.h"
#include "object/Entity.h"
#include "object/entity_alive.h"
#include "base/game_event.h"
#include "object/GameObject.h"
#include "base/Hit.h"
#include "object/IPlayer.h"
#include "object/Screen.h"
#include "object/script_entity.h"
#include "xrEngine/IGame_Level.h"
#include "base/alife_space.h"
#include "xrUICore/Windows/UIWindow.h"

void CBaseMonster::feel_sound_new(IGameObject* who, int eType, const CSound_UserDataPtr& user_data,
    const Fvector& position, float power)
{
    if (!g_Alive() || !kind().traits.hearing)
        return;

    // ignore my sounds
    if (this == who)
        return;

    if (user_data)
        user_data->accept(sound_user_data_visitor());

    // ignore unknown sounds
    // XXX: should be correct, but it's not good to use magic number
    if (eType == static_cast<int>(0xffffffff))
        return;

    // ignore distant sounds
    Fvector center;
    Center(center);
    float dist = center.distance_to(position);
    if (dist > db().m_max_hear_dist)
        return;

    // ignore sounds if not from enemies
    CEntityAlive* entity = smart_cast<CEntityAlive*>(who);

    // ignore sound if enemy drop a weapon on death
    if (!entity && ((eType & SOUND_TYPE_ITEM_HIDING) == SOUND_TYPE_ITEM_HIDING))
        return;

    if (entity && (!EnemyMan.is_enemy(entity)))
        return;

    if ((eType & SOUND_TYPE_WEAPON_SHOOTING) == SOUND_TYPE_WEAPON_SHOOTING)
        power = 1.f;

    if (((eType & SOUND_TYPE_WEAPON_BULLET_HIT) == SOUND_TYPE_WEAPON_BULLET_HIT) && (dist < 2.f))
        HitMemory.add_hit(who, eSideFront);

    // execute callback
    sound_callback(who, eType, position, power);

    // register in sound memory
    if (power >= db().m_fSoundThreshold)
    {
        SoundMemory.HearSound(who, eType, position, power, Device.dwTimeGlobal);
    }
}
#define MAX_LOCK_TIME 2.f

void CBaseMonster::HitEntity(
    const CEntity* pEntity, float fDamage, float impulse, Fvector& dir, ALife::EHitType hit_type, bool draw_hit_marks)
{
    for (const auto& part : m_parts)
        part->on_blow(pEntity, impulse);

    if (!g_Alive())
        return;
    if (!pEntity || pEntity->getDestroy())
        return;

    if (!EnemyMan.get_enemy())
        return;

    if (EnemyMan.get_enemy() == pEntity)
    {
        Fvector position_in_bone_space;
        position_in_bone_space.set(0.f, 0.f, 0.f);

        // перевод из локальных координат в мировые вектора направления импульса
        Fvector hit_dir;
        XFORM().transform_dir(hit_dir, dir);
        hit_dir.normalize();

        CEntity* pEntityNC = const_cast<CEntity*>(pEntity);
        VERIFY(pEntityNC);

        SHit HS;
        HS.whoID = ID();
        HS.weaponID = ID();
        HS.dir = hit_dir;
        HS.power = fDamage;
        HS.boneID = smart_cast<IKinematics*>(pEntityNC->Visual())->LL_GetBoneRoot();
        HS.p_in_bone_space = position_in_bone_space;
        HS.impulse = impulse;
        HS.hit_type = hit_type;
        Level().Post(GameEvent::Hit(pEntityNC->ID(), HS));

        if (pEntityNC == Actor() && draw_hit_marks)
        {
            CUIStatic* const claws = screen::notice("monster_claws", false);

            float h1, p1;
            Device.vCameraDirection.getHP(h1, p1);
            Fvector hd = hit_dir;
            hd.mul(-1);
            float d = -h1 + hd.getH();
            claws->SetHeading(d);
            Fvector2 wnd_pos = claws->GetWndPos();
            wnd_pos.y -= 400.0f * _cos(d);
            wnd_pos.x -= 500.0f * _sin(d);
            claws->SetWndPos(wnd_pos);

            // SetAttackEffector			();

            float time_to_lock = fDamage * MAX_LOCK_TIME;
            clamp(time_to_lock, 0.f, MAX_LOCK_TIME);
            Actor()->lock_accel_for(int(time_to_lock * 1000));

            //////////////////////////////////////////////////////////////////////////
            //
            //////////////////////////////////////////////////////////////////////////

            CEffectorCam* ce = Actor()->Cameras().GetCamEffector((ECamEffectorType)effBigMonsterHit);
            if (!ce)
            {
                const shared_str& eff_sect = pSettings->r_string(cNameSect(), "actor_hit_effect");
                if (eff_sect.c_str())
                {
                    int id = -1;
                    Fvector cam_pos, cam_dir, cam_norm;
                    Actor()->cam_Active()->Get(cam_pos, cam_dir, cam_norm);
                    cam_dir.normalize_safe();
                    dir.normalize_safe();

                    float ang_diff = angle_difference(cam_dir.getH(), dir.getH());
                    Fvector cp;
                    cp.crossproduct(cam_dir, dir);
                    bool bUp = (cp.y > 0.0f);

                    Fvector cross;
                    cross.crossproduct(cam_dir, dir);
                    VERIFY(ang_diff >= 0.0f && ang_diff <= PI);

                    float _s1 = PI_DIV_8;
                    float _s2 = _s1 + PI_DIV_4;
                    float _s3 = _s2 + PI_DIV_4;
                    float _s4 = _s3 + PI_DIV_4;

                    if (ang_diff <= _s1)
                    {
                        id = 2;
                    }
                    else
                    {
                        if (ang_diff > _s1 && ang_diff <= _s2)
                        {
                            id = (bUp) ? 5 : 7;
                        }
                        else if (ang_diff > _s2 && ang_diff <= _s3)
                        {
                            id = (bUp) ? 3 : 1;
                        }
                        else if (ang_diff > _s3 && ang_diff <= _s4)
                        {
                            id = (bUp) ? 4 : 6;
                        }
                        else if (ang_diff > _s4)
                        {
                            id = 0;
                        }
                        else
                        {
                            VERIFY(0);
                        }
                    }

                    string64 sect_name;

                    xr_sprintf(sect_name, "%s_%d", eff_sect.c_str(), id);
                    AddEffector(the_player()->Cameras(), effBigMonsterHit, sect_name, fDamage);
                }
            }
            //////////////////////////////////////////////////////////////////////////
        }

        Morale.on_attack_success();

        m_time_last_attack_success = Device.dwTimeGlobal;
    }
}

Perception::Notice CBaseMonster::eye_notices(IGameObject& object)
{
    using Perception::Notice;

    if (m_bSleep || !kind().traits.sight || !object.cast_entity())
        return Notice::Nothing;

    // Of the living only the enemies are looked at; from its own kind it learns whom they fight.
    const CEntityAlive* creature = object.cast_entity_alive();
    if (creature && creature->g_Alive() && !EnemyMan.is_enemy(creature))
        return object.cast_base_monster() ? Notice::Kin : Notice::Nothing;
    return Notice::Look;
}

void CBaseMonster::HitSignal(float amount, Fvector& vLocalDir, IGameObject* who, s16 element)
{
    if (!g_Alive())
        return;

    feel_sound_new(who, SOUND_TYPE_WEAPON_SHOOTING, nullptr, who->Position(), 1.f);
    if (g_Alive())
        sound().play(MonsterSound::eMonsterSoundTakeDamage);

    if (element < 0)
        return;

    // Определить направление хита (перед || зад || лево || право)
    float yaw, pitch;
    vLocalDir.getHP(yaw, pitch);

    yaw = angle_normalize(yaw);

    EHitSide hit_side = eSideFront;
    if ((yaw >= PI_DIV_4) && (yaw <= 3 * PI_DIV_4))
        hit_side = eSideLeft;
    else if ((yaw >= 3 * PI_DIV_4) && (yaw <= 5 * PI_DIV_4))
        hit_side = eSideBack;
    else if ((yaw >= 5 * PI_DIV_4) && (yaw <= 7 * PI_DIV_4))
        hit_side = eSideRight;

    anim().FX_Play(hit_side, 1.0f);

    HitMemory.add_hit(who, hit_side);

    Morale.on_hit();

    if (const auto& listener = callback(GameObject::eHit))
        listener(lua_game_object(), amount, vLocalDir, CGameObject::lua_game_object(who), element);

    // если нейтрал - добавить как врага
    CEntityAlive* obj = smart_cast<CEntityAlive*>(who);
    if (obj && (tfGetRelationType(obj) == ALife::eRelationTypeNeutral))
        EnemyMemory.learn(*obj, Perception::Source::hit);
}

void CBaseMonster::SetAttackEffector()
{
    CActor* pA = smart_cast<CActor*>(Level().CurrentEntity());
    if (pA)
    {
        Actor()->Cameras().AddCamEffector(
            xr_new<CMonsterEffectorHit>(db().m_attack_effector.ce_time, db().m_attack_effector.ce_amplitude,
                db().m_attack_effector.ce_period_number, db().m_attack_effector.ce_power));
        Actor()->Cameras().AddPPEffector(xr_new<CMonsterEffector>(db().m_attack_effector.ppi, db().m_attack_effector.time,
            db().m_attack_effector.time_attack, db().m_attack_effector.time_release));
    }
}

void CBaseMonster::Hit_Psy(IGameObject* object, float value)
{
    SHit HS;
    HS.whoID = ID();
    HS.weaponID = ID();
    HS.dir = Fvector().set(0.f, 1.f, 0.f);
    HS.power = value;
    HS.boneID = BI_NONE;
    HS.p_in_bone_space = Fvector().set(0.f, 0.f, 0.f);
    HS.impulse = 0.f;
    HS.hit_type = ALife::eHitTypeTelepatic;
    Level().Post(GameEvent::Hit(object->ID(), HS));
}

void CBaseMonster::Hit_Wound(IGameObject* object, float value, const Fvector& dir, float impulse)
{
    SHit HS;
    HS.whoID = ID();
    HS.weaponID = ID();
    HS.dir = dir;
    HS.power = value;
    HS.boneID = smart_cast<IKinematics*>(object->Visual())->LL_GetBoneRoot();
    HS.p_in_bone_space = Fvector().set(0.f, 0.f, 0.f);
    HS.impulse = impulse;
    HS.hit_type = ALife::eHitTypeWound;
    Level().Post(GameEvent::Hit(object->ID(), HS));
}

bool CBaseMonster::critical_wound_external_conditions_suitable()
{
    if (!control().check_start_conditions(ControlCom::eControlSequencer))
        return false;

    if (!anim().IsStandCurAnim())
        return false;

    return true;
}

void CBaseMonster::critical_wounded_state_start()
{
    VERIFY(m_critical_wound_type != u32(-1));

    LPCSTR anim = nullptr;
    switch (m_critical_wound_type)
    {
    case critical_wound_type_head: anim = m_critical_wound_anim_head; break;
    case critical_wound_type_torso: anim = m_critical_wound_anim_torso; break;
    case critical_wound_type_legs: anim = m_critical_wound_anim_legs; break;
    }

    VERIFY(anim);
    com_man().critical_wound(anim);
}
