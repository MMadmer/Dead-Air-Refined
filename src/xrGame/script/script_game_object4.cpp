////////////////////////////////////////////////////////////////////////////
// script_game_object_trader.сpp :	функции для торговли и торговцев
//////////////////////////////////////////////////////////////////////////

#include "pch_script.h"
#include "object/script_game_object.h"
#include "object/GameObject.h"

#include "creature/ai/trader/ai_trader.h"

#include "creature/ai/stalker/ai_stalker.h"
#include "creature/stalker_movement_manager_smart_cover.h"

#include "base/sight_manager_space.h"
#include "creature/sight_control_action.h"
#include "creature/sight_manager.h"
#include "item/InventoryBox.h"
#include "place/ZoneCampfire.h"
#include "object/PhysicObject.h"
#include "item/Artefact.h"
#include "creature/stalker_sound_data.h"

// AVO: for functions for testing object class
//#include "car.h"
//#include "helicopter.h"
#include "player/Actor.h"
#include "item/CustomOutfit.h"
//#include "CustomZone.h"
#include "creature/ai/monsters/basemonster/base_monster.h"
#include "item/item_kinds.h"
#include "item/WeaponMagazinedWGrenade.h"
#include "base/ai_monster_space.h"
#include "creature/CustomMonster.h"
#include "place/CustomZone.h"
#include "object/Entity.h"
#include "object/entity_alive.h"
#include "object/condition/Vitals.h"
#include "item/HudItem.h"
#include "item/inventory_item.h"
#include "item/InventoryOwner.h"
#include "creature/movement_manager.h"
#include "object/ParticlesPlayer.h"
#include "creature/setup_manager.h"
#include "creature/sight_action.h"
#include "creature/sound_player.h"
#include "object/space_restrictor.h"
#include "creature/stalker_movement_manager_base.h"
#include "item/Weapon.h"
#include "item/WeaponAmmo.h"
#include "item/WeaponMagazined.h"

#include "xrCore/Tuning.h"

class CWeapon;

namespace
{
// configs\engine\spoken_sounds.ltx
struct SpokenSound
{
    shared_str bone;

    void Read(const Tuning::Section& in) { in(bone, "bone"); }
};
const Tuning::Table<SpokenSound> g_spoken_sound{"engine_spoken_sound"};
} // namespace

//////////////////////////////////////////////////////////////////////////
//////////////////////////////////////////////////////////////////////////
//////////////////////////////////////////////////////////////////////////

bool CScriptGameObject::is_body_turning() const
{
    CCustomMonster* monster = smart_cast<CCustomMonster*>(&object());
    if (!monster)
    {
        GEnv.ScriptEngine->script_log(LuaMessageType::Error, "CGameObject : cannot access class member is_turning!");
        return (false);
    }

    CAI_Stalker* stalker = smart_cast<CAI_Stalker*>(monster);
    if (!stalker)
        return (!fis_zero(angle_difference(
            monster->movement().body_orientation().target.yaw, monster->movement().body_orientation().current.yaw)));
    else
        return (!fis_zero(angle_difference(stalker->movement().head_orientation().target.yaw,
                    stalker->movement().head_orientation().current.yaw)) ||
            !fis_zero(angle_difference(monster->movement().body_orientation().target.yaw,
                monster->movement().body_orientation().current.yaw)));
}

////////////////////////////////////////////////////////////////////////////
////////////////////////////////////////////////////////////////////////////
////////////////////////////////////////////////////////////////////////////

u32 CScriptGameObject::add_sound(
    LPCSTR prefix, u32 max_count, ESoundTypes type, u32 priority, u32 mask, u32 internal_type, LPCSTR bone_name)
{
    CCustomMonster* monster = smart_cast<CCustomMonster*>(&object());
    if (!monster)
    {
        GEnv.ScriptEngine->script_log(LuaMessageType::Error, "CSoundPlayer : cannot access class member add!");
        return (0);
    }
    else
        return (monster->sound().add(prefix, max_count, type, priority, mask, internal_type, bone_name));
}

u32 CScriptGameObject::add_combat_sound(
    LPCSTR prefix, u32 max_count, ESoundTypes type, u32 priority, u32 mask, u32 internal_type, LPCSTR bone_name)
{
    CAI_Stalker* const stalker = smart_cast<CAI_Stalker*>(&object());
    if (!stalker)
    {
        GEnv.ScriptEngine->script_log(LuaMessageType::Error, "CSoundPlayer : cannot access class member add!");
        return (0);
    }
    else
        return (stalker->sound().add(
            prefix, max_count, type, priority, mask, internal_type, bone_name, xr_new<CStalkerSoundData>(stalker)));
}

u32 CScriptGameObject::add_sound(
    LPCSTR prefix, u32 max_count, ESoundTypes type, u32 priority, u32 mask, u32 internal_type)
{
    return (add_sound(prefix, max_count, type, priority, mask, internal_type, g_spoken_sound->bone.c_str()));
}

void CScriptGameObject::remove_sound(u32 internal_type)
{
    CCustomMonster* monster = smart_cast<CCustomMonster*>(&object());
    if (!monster)
        GEnv.ScriptEngine->script_log(LuaMessageType::Error, "CSoundPlayer : cannot access class member add!");
    else
        monster->sound().remove(internal_type);
}

void CScriptGameObject::set_sound_mask(u32 sound_mask)
{
    CCustomMonster* monster = smart_cast<CCustomMonster*>(&object());
    if (!monster)
        GEnv.ScriptEngine->script_log(
            LuaMessageType::Error, "CSoundPlayer : cannot access class member set_sound_mask!");
    else
    {
        CEntityAlive* entity_alive = smart_cast<CEntityAlive*>(monster);
        if (entity_alive)
        {
            VERIFY2(entity_alive->g_Alive(), "Stalkers talk after death??? Say why??");
        }
        monster->sound().set_sound_mask(sound_mask);
    }
}

void CScriptGameObject::play_sound(u32 internal_type)
{
    CCustomMonster* monster = smart_cast<CCustomMonster*>(&object());
    if (!monster)
        GEnv.ScriptEngine->script_log(LuaMessageType::Error, "CSoundPlayer : cannot access class member play!");
    else
        monster->sound().play(internal_type);
}

void CScriptGameObject::play_sound(u32 internal_type, u32 max_start_time)
{
    CCustomMonster* monster = smart_cast<CCustomMonster*>(&object());
    if (!monster)
        GEnv.ScriptEngine->script_log(LuaMessageType::Error, "CSoundPlayer : cannot access class member play!");
    else
        monster->sound().play(internal_type, max_start_time);
}

void CScriptGameObject::play_sound(u32 internal_type, u32 max_start_time, u32 min_start_time)
{
    CCustomMonster* monster = smart_cast<CCustomMonster*>(&object());
    if (!monster)
        GEnv.ScriptEngine->script_log(LuaMessageType::Error, "CSoundPlayer : cannot access class member play!");
    else
        monster->sound().play(internal_type, max_start_time, min_start_time);
}

void CScriptGameObject::play_sound(u32 internal_type, u32 max_start_time, u32 min_start_time, u32 max_stop_time)
{
    CCustomMonster* monster = smart_cast<CCustomMonster*>(&object());
    if (!monster)
        GEnv.ScriptEngine->script_log(LuaMessageType::Error, "CSoundPlayer : cannot access class member play!");
    else
        monster->sound().play(internal_type, max_start_time, min_start_time, max_stop_time);
}

void CScriptGameObject::play_sound(
    u32 internal_type, u32 max_start_time, u32 min_start_time, u32 max_stop_time, u32 min_stop_time)
{
    CCustomMonster* monster = smart_cast<CCustomMonster*>(&object());
    if (!monster)
        GEnv.ScriptEngine->script_log(LuaMessageType::Error, "CSoundPlayer : cannot access class member play!");
    else
        monster->sound().play(internal_type, max_start_time, min_start_time, max_stop_time, min_stop_time);
}

void CScriptGameObject::play_sound(
    u32 internal_type, u32 max_start_time, u32 min_start_time, u32 max_stop_time, u32 min_stop_time, u32 id)
{
    CCustomMonster* monster = smart_cast<CCustomMonster*>(&object());
    if (!monster)
        GEnv.ScriptEngine->script_log(LuaMessageType::Error, "CSoundPlayer : cannot access class member play!");
    else
        monster->sound().play(internal_type, max_start_time, min_start_time, max_stop_time, min_stop_time, id);
}

int CScriptGameObject::active_sound_count(bool only_playing)
{
    CCustomMonster* monster = smart_cast<CCustomMonster*>(&object());
    if (!monster)
    {
        GEnv.ScriptEngine->script_log(
            LuaMessageType::Error, "CGameObject : cannot access class member active_sound_count!");
        return (-1);
    }
    else
        return (monster->sound().active_sound_count(only_playing));
}

int CScriptGameObject::active_sound_count() { return (active_sound_count(false)); }
bool CScriptGameObject::wounded() const
{
    const CAI_Stalker* stalker = smart_cast<const CAI_Stalker*>(&object());
    if (!stalker)
    {
        GEnv.ScriptEngine->script_log(LuaMessageType::Error, "CAI_Stalker : cannot access class member wounded!");
        return (false);
    }

    return (stalker->wounded());
}

void CScriptGameObject::wounded(bool value)
{
    CAI_Stalker* stalker = smart_cast<CAI_Stalker*>(&object());
    if (!stalker)
    {
        GEnv.ScriptEngine->script_log(LuaMessageType::Error, "CAI_Stalker : cannot access class member wounded!");
        return;
    }

    stalker->wounded(value);
}

CSightParams CScriptGameObject::sight_params()
{
    CAI_Stalker* stalker = smart_cast<CAI_Stalker*>(&object());
    if (!stalker)
    {
        GEnv.ScriptEngine->script_log(
            LuaMessageType::Error, "CAI_Stalker : cannot access class member sight_params!");

        CSightParams result;
        result.m_object = nullptr;
        result.m_vector = Fvector().set(flt_max, flt_max, flt_max);
        result.m_sight_type = SightManager::eSightTypeDummy;
        return (result);
    }

    stalker->sight().forget_lost();
    const CSightControlAction& action = stalker->sight().current_action();
    CSightParams result;
    result.m_sight_type = action.sight_type();
    result.m_object = action.object_to_look() ? action.object_to_look()->lua_game_object() : nullptr;
    result.m_vector = action.vector3d();
    return (result);
}

bool CScriptGameObject::critically_wounded()
{
    CCustomMonster* custom_monster = smart_cast<CCustomMonster*>(&object());
    if (!custom_monster)
    {
        GEnv.ScriptEngine->script_log(
            LuaMessageType::Error, "CCustomMonster : cannot access class member critically_wounded!");
        return (false);
    }

    return (custom_monster->critically_wounded());
}

bool CScriptGameObject::IsInvBoxEmpty()
{
    CInventoryBox* ib = smart_cast<CInventoryBox*>(&object());
    if (!ib)
        return (false);
    else
        return ib->IsEmpty();
}

bool CScriptGameObject::inv_box_closed(bool status, LPCSTR reason)
{
    CInventoryBox* ib = smart_cast<CInventoryBox*>(&object());
    if (!ib)
    {
        return false;
    }
    else
    {
        ib->set_closed(status, reason);
        return true;
    }
}

bool CScriptGameObject::inv_box_closed_status()
{
    CInventoryBox* ib = smart_cast<CInventoryBox*>(&object());
    if (!ib)
    {
        return false;
    }
    else
    {
        return ib->closed();
    }
}

bool CScriptGameObject::inv_box_can_take(bool status)
{
    CInventoryBox* ib = smart_cast<CInventoryBox*>(&object());
    if (!ib)
    {
        return false;
    }
    else
    {
        ib->set_can_take(status);
        return true;
    }
}

bool CScriptGameObject::inv_box_can_take_status()
{
    CInventoryBox* ib = smart_cast<CInventoryBox*>(&object());
    if (!ib)
    {
        return false;
    }
    else
    {
        return ib->can_take();
    }
}

CZoneCampfire* CScriptGameObject::get_campfire() { return smart_cast<CZoneCampfire*>(&object()); }
CArtefact* CScriptGameObject::get_artefact() { return smart_cast<CArtefact*>(&object()); }
CPhysicObject* CScriptGameObject::get_physics_object() { return smart_cast<CPhysicObject*>(&object()); }

void CScriptGameObject::start_particles(LPCSTR pname, LPCSTR bone)
{
    CParticlesPlayer* PP = smart_cast<CParticlesPlayer*>(&object());
    if (!PP)
        return;

    IKinematics* K = smart_cast<IKinematics*>(object().Visual());
    R_ASSERT1_CURE(K, { return; });

    u16 play_bone = K->LL_BoneID(bone);
    R_ASSERT(play_bone != BI_NONE);
    if (K->LL_GetBoneVisible(play_bone))
        PP->StartParticles(pname, play_bone, Fvector().set(0, 1, 0), 9999);
    else
        GEnv.ScriptEngine->script_log(
            LuaMessageType::Error, "Cant start particles, bone [%s] is not visible now", bone);
}

void CScriptGameObject::stop_particles(LPCSTR pname, LPCSTR bone)
{
    CParticlesPlayer* PP = smart_cast<CParticlesPlayer*>(&object());
    if (!PP)
        return;

    IKinematics* K = smart_cast<IKinematics*>(object().Visual());
    R_ASSERT1_CURE(K, { return; });

    u16 play_bone = K->LL_BoneID(bone);
    R_ASSERT(play_bone != BI_NONE);

    if (K->LL_GetBoneVisible(play_bone))
        PP->StopParticles(9999, play_bone, true);
    else
        GEnv.ScriptEngine->script_log(
            LuaMessageType::Error, "Cant stop particles, bone [%s] is not visible now", bone);
}

//AVO: directly set entity health instead of going through normal health property which operates on delta
void CScriptGameObject::SetHealthEx(float hp)
{
    CEntity* obj = smart_cast<CEntity*>(&object());
    if (!obj) return;
    clamp(hp, g_living_body->health_least, 1.0f);
    obj->SetfHealth(hp);
}
//-AVO

// AVO: functions for testing object class
// Credits: KD
#define TEST_OBJECT_CLASS(funcname, classname)\
    bool funcname() const\
    {\
        if (smart_cast<classname*>(&object()))\
            return true;\
        return false;\
    }

TEST_OBJECT_CLASS(CScriptGameObject::IsEntityAlive, CEntityAlive)
TEST_OBJECT_CLASS(CScriptGameObject::IsInventoryItem, CInventoryItem)
TEST_OBJECT_CLASS(CScriptGameObject::IsInventoryOwner, CInventoryOwner)
TEST_OBJECT_CLASS(CScriptGameObject::IsActor, CActor)
TEST_OBJECT_CLASS(CScriptGameObject::IsCustomMonster, CCustomMonster)
TEST_OBJECT_CLASS(CScriptGameObject::IsWeapon, CWeapon)
TEST_OBJECT_CLASS(CScriptGameObject::IsCustomOutfit, CCustomOutfit)
TEST_OBJECT_CLASS(CScriptGameObject::IsScope, CScope)
TEST_OBJECT_CLASS(CScriptGameObject::IsSilencer, CSilencer)
TEST_OBJECT_CLASS(CScriptGameObject::IsGrenadeLauncher, CGrenadeLauncher)
TEST_OBJECT_CLASS(CScriptGameObject::IsWeaponMagazined, CWeaponMagazined)
TEST_OBJECT_CLASS(CScriptGameObject::IsSpaceRestrictor, CSpaceRestrictor)
TEST_OBJECT_CLASS(CScriptGameObject::IsStalker, CAI_Stalker)
TEST_OBJECT_CLASS(CScriptGameObject::IsAnomaly, CCustomZone)
TEST_OBJECT_CLASS(CScriptGameObject::IsMonster, CBaseMonster)
TEST_OBJECT_CLASS(CScriptGameObject::IsTrader, CAI_Trader)
TEST_OBJECT_CLASS(CScriptGameObject::IsHudItem, CHudItem)
//TEST_OBJECT_CLASS(CScriptGameObject::IsFoodItem, CFoodItem)
TEST_OBJECT_CLASS(CScriptGameObject::IsArtefact, CArtefact)
TEST_OBJECT_CLASS(CScriptGameObject::IsAmmo, CWeaponAmmo)
TEST_OBJECT_CLASS(CScriptGameObject::IsWeaponGL, CWeaponMagazinedWGrenade)
TEST_OBJECT_CLASS(CScriptGameObject::IsInventoryBox, CInventoryBox)
