#include "pch_script.h"
#include "script_game_object.h"
#include "script_game_object_impl.h"
#include "ai/monsters/parts/alien_view.h"
#include "ai/monsters/parts/carry_off.h"
#include "ai/monsters/parts/veil.h"
#include "ai/monsters/species.h"
#include "ai/monsters/poltergeist/poltergeist.h"
#include "ai/monsters/burer/burer.h"
#include "ai/monsters/parts/fake_death.h"
#include "script_sound_info.h"
#include "script_monster_hit_info.h"
#include "ai/monsters/monster_home.h"
#include "ai/monsters/control_animation_base.h"

//////////////////////////////////////////////////////////////////////////
// Burer

void CScriptGameObject::set_force_anti_aim(bool force)
{
    CBaseMonster* monster = smart_cast<CBaseMonster*>(&object());
    if (!monster)
    {
        GEnv.ScriptEngine->script_log(LuaMessageType::Error, "object is not CBaseMonster to call set_force_anti_aim");
        return;
    }

    monster->set_force_anti_aim(force);
}

bool CScriptGameObject::get_force_anti_aim()
{
    CBaseMonster* monster = smart_cast<CBaseMonster*>(&object());
    if (!monster)
    {
        GEnv.ScriptEngine->script_log(LuaMessageType::Error, "object is not CBaseMonster to call get_force_anti_aim");
        return false;
    }

    return monster->get_force_anti_aim();
}

void CScriptGameObject::burer_set_force_gravi_attack(bool force)
{
    CBurer* monster = smart_cast<CBurer*>(&object());
    if (!monster)
    {
        GEnv.ScriptEngine->script_log(
            LuaMessageType::Error, "object is not CBurer to call burer_set_force_gravi_attack");
        return;
    }

    monster->set_force_gravi_attack(force);
}

bool CScriptGameObject::burer_get_force_gravi_attack()
{
    CBurer* monster = smart_cast<CBurer*>(&object());
    if (!monster)
    {
        GEnv.ScriptEngine->script_log(
            LuaMessageType::Error, "object is not CBurer to call burer_set_force_gravi_attack");
        return false;
    }

    return monster->get_force_gravi_attack();
}

//////////////////////////////////////////////////////////////////////////
// Poltergeist

void CScriptGameObject::poltergeist_set_actor_ignore(bool ignore)
{
    CPoltergeist* monster = smart_cast<CPoltergeist*>(&object());
    if (!monster)
    {
        GEnv.ScriptEngine->script_log(
            LuaMessageType::Error, "object is not Poltergeist to call poltergeist_set_actor_ignore");
        return;
    }

    monster->set_actor_ignore(ignore);
}

bool CScriptGameObject::poltergeist_get_actor_ignore()
{
    CPoltergeist* monster = smart_cast<CPoltergeist*>(&object());
    if (!monster)
    {
        GEnv.ScriptEngine->script_log(
            LuaMessageType::Error, "object is not Poltergeist to call poltergeist_get_actor_ignore");
        return false;
    }

    return monster->get_actor_ignore();
}

//////////////////////////////////////////////////////////////////////////
// What a part of a monster does

namespace
{
// Without the part the script is told what it cannot do.
template <class Part>
Part* part_of(CGameObject& object, pcstr asked)
{
    CBaseMonster* const monster = object.cast_base_monster();
    Part* const part = monster ? monster->part<Part>() : nullptr;
    if (!part)
        GEnv.ScriptEngine->script_log(LuaMessageType::Error, "%s : the object cannot do it!", asked);
    return part;
}

CAI_Bloodsucker* as_bloodsucker(CGameObject& object, pcstr asked)
{
    CAI_Bloodsucker* const monster = smart_cast<CAI_Bloodsucker*>(&object);
    if (!monster)
        GEnv.ScriptEngine->script_log(LuaMessageType::Error, "%s : the object is not a bloodsucker!", asked);
    return monster;
}
} // namespace

void CScriptGameObject::force_visibility_state(int state)
{
    if (Veil* const veil = part_of<Veil>(object(), "force_visibility_state"))
        veil->force(Veil::State(state));
}

int CScriptGameObject::get_visibility_state()
{
    const Veil* const veil = part_of<Veil>(object(), "get_visibility_state");
    return int(veil ? veil->state() : Veil::State::Seen);
}

void CScriptGameObject::set_override_animation(pcstr anim_name)
{
    CBaseMonster* monster = smart_cast<CBaseMonster*>(&object());
    if (!monster)
    {
        GEnv.ScriptEngine->script_log(LuaMessageType::Error, "object is not of CBaseMonster class!");
        return;
    }

    monster->anim().set_override_animation(anim_name);
}

void CScriptGameObject::clear_override_animation()
{
    CBaseMonster* monster = smart_cast<CBaseMonster*>(&object());
    if (!monster)
    {
        GEnv.ScriptEngine->script_log(LuaMessageType::Error, "object is not of CBaseMonster class!");
        return;
    }

    monster->anim().clear_override_animation();
}

void CScriptGameObject::force_stand_sleep_animation(u32 index)
{
    if (CAI_Bloodsucker* const monster = as_bloodsucker(object(), "force_stand_sleep_animation"))
        monster->anim().set_override_animation(eAnimSleepStanding, index);
}

void CScriptGameObject::release_stand_sleep_animation()
{
    if (CAI_Bloodsucker* const monster = as_bloodsucker(object(), "release_stand_sleep_animation"))
        monster->anim().clear_override_animation();
}

void CScriptGameObject::set_invisible(bool val)
{
    if (Veil* const veil = part_of<Veil>(object(), "set_invisible"))
        veil->vanish(val);
}

// It is always the script's to say: there is nothing to switch.
void CScriptGameObject::set_manual_invisibility(bool /*val*/) { part_of<Veil>(object(), "set_manual_invisibility"); }

void CScriptGameObject::bloodsucker_drag_jump(CScriptGameObject* e, LPCSTR e_str, const Fvector& position, float factor)
{
    if (CarryOff* const carries = part_of<CarryOff>(object(), "bloodsucker_drag_jump"))
        carries->send(smart_cast<CEntityAlive*>(&e->object()), e_str, position, factor);
}

void CScriptGameObject::set_enemy(CScriptGameObject* e)
{
    if (CAI_Bloodsucker* const monster = as_bloodsucker(object(), "set_enemy"))
        monster->SetEnemy(smart_cast<CEntityAlive*>(&e->object()));
}

void CScriptGameObject::set_vis_state(float val)
{
    Veil* const veil = part_of<Veil>(object(), "set_vis_state");
    if (!veil)
        return;
    if (val == 1.f)
        veil->order_to_show();
    else if (val == -1.f)
        veil->order_to_hide();
}

void CScriptGameObject::off_collision(bool val)
{
    if (CarryOff* const carries = part_of<CarryOff>(object(), "off_collision"))
        carries->pass_through(val);
}

void CScriptGameObject::set_alien_control(bool val)
{
    AlienView* const view = part_of<AlienView>(object(), "set_alien_control");
    if (!view)
        return;
    if (val)
        view->open();
    else
        view->close();
}

CScriptSoundInfo CScriptGameObject::GetSoundInfo()
{
    CScriptSoundInfo ret_val;

    CBaseMonster* l_tpMonster = smart_cast<CBaseMonster*>(&object());
    if (l_tpMonster)
    {
        if (l_tpMonster->SoundMemory.IsRememberSound())
        {
            SoundElem se;
            bool bDangerous;
            l_tpMonster->SoundMemory.GetSound(se, bDangerous);

            const CGameObject* pO = smart_cast<const CGameObject*>(se.who);
            ret_val.set(
                (pO && !pO->getDestroy()) ? pO->lua_game_object() : nullptr, bDangerous, se.position, se.power, int(se.time));
        }
    }
    else
    {
        GEnv.ScriptEngine->script_log(
            LuaMessageType::Error, "CScriptGameObject : cannot access class member GetSoundInfo!");
    }
    return (ret_val);
}

CScriptMonsterHitInfo CScriptGameObject::GetMonsterHitInfo()
{
    CScriptMonsterHitInfo ret_val;

    CBaseMonster* l_tpMonster = smart_cast<CBaseMonster*>(&object());
    if (l_tpMonster)
    {
        if (l_tpMonster->HitMemory.is_hit())
        {
            CGameObject* pO = smart_cast<CGameObject*>(l_tpMonster->HitMemory.get_last_hit_object());
            ret_val.set((pO && !pO->getDestroy()) ? pO->lua_game_object() : nullptr,
                l_tpMonster->HitMemory.get_last_hit_dir(), l_tpMonster->HitMemory.get_last_hit_time());
        }
    }
    else
    {
        GEnv.ScriptEngine->script_log(
            LuaMessageType::Error, "CScriptGameObject : cannot access class member GetMonsterHitInfo!");
    }
    return (ret_val);
}

//////////////////////////////////////////////////////////////////////////
// CBaseMonster
void CScriptGameObject::skip_transfer_enemy(bool val)
{
    CBaseMonster* monster = smart_cast<CBaseMonster*>(&object());
    if (monster)
        monster->skip_transfer_enemy(val);
}

void CScriptGameObject::set_home(LPCSTR name, float r_min, float r_max, bool aggressive, float r_mid)
{
    CBaseMonster* monster = smart_cast<CBaseMonster*>(&object());
    if (monster)
        monster->Home->setup(name, r_min, r_max, aggressive, r_mid);
}
void CScriptGameObject::set_home(u32 lv_ID, float r_min, float r_max, bool aggressive, float r_mid)
{
    CBaseMonster* monster = smart_cast<CBaseMonster*>(&object());
    if (monster)
        monster->Home->setup(lv_ID, r_min, r_max, aggressive, r_mid);
}
void CScriptGameObject::remove_home()
{
    CBaseMonster* monster = smart_cast<CBaseMonster*>(&object());
    if (monster)
        monster->Home->remove_home();
}

bool CScriptGameObject::fake_death_fall_down()
{
    const CBaseMonster* const monster = smart_cast<CBaseMonster*>(&object());
    FakeDeath* const fake_death = monster ? monster->part<FakeDeath>() : nullptr;
    if (!fake_death)
    {
        GEnv.ScriptEngine->script_log(
            LuaMessageType::Error, "CZombie : cannot access class member fake_death_fall_down!");
        return false;
    }

    return fake_death->fall_down();
}
void CScriptGameObject::fake_death_stand_up()
{
    const CBaseMonster* const monster = smart_cast<CBaseMonster*>(&object());
    FakeDeath* const fake_death = monster ? monster->part<FakeDeath>() : nullptr;
    if (!fake_death)
    {
        GEnv.ScriptEngine->script_log(
            LuaMessageType::Error, "CZombie : cannot access class member fake_death_fall_down!");
        return;
    }

    fake_death->stand_up();
}

void CScriptGameObject::berserk()
{
    CBaseMonster* monster = smart_cast<CBaseMonster*>(&object());
    if (monster)
        monster->set_berserk();
}

void CScriptGameObject::set_custom_panic_threshold(float value)
{
    CBaseMonster* monster = smart_cast<CBaseMonster*>(&object());
    if (monster)
        monster->set_custom_panic_threshold(value);
}

void CScriptGameObject::set_default_panic_threshold()
{
    CBaseMonster* monster = smart_cast<CBaseMonster*>(&object());
    if (monster)
        monster->set_default_panic_threshold();
}
