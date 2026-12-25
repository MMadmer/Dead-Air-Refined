////////////////////////////////////////////////////////////////////////////
//	Module 		: script_game_object_script3.cpp
//	Created 	: 17.11.2004
//  Modified 	: 17.11.2004
//	Author		: Dmitriy Iassenev
//	Description : Script game object class script export
////////////////////////////////////////////////////////////////////////////

#include "pch_script.h"
#include "object/script_game_object.h"
#include "object/GameObject.h"
#include "creature/script_watch_action.h"
#include "creature/da_ai_knowledge.h"
#include "base/ai_space.h"
#include "xrScriptEngine/script_enum.hpp"
#include "creature/cover_evaluators.h"
#include "creature/cover_point.h"
#include "creature/cover_manager.h"
#include "creature/ai/stalker/ai_stalker.h"
#include "creature/stalker_animation_manager.h"
#include "item/Weapon.h"
#include "item/Inventory.h"
#include "item/da_artefact_container.h"
#include "place/CustomZone.h"
#include "object/triggers/LevelTriggers.h"
#include "creature/patrol_path_manager.h"
#include "creature/memory_manager.h"
#include "object/visual_memory_manager.h"
#include "creature/sound_memory_manager.h"
#include "creature/hit_memory_manager.h"
#include "creature/sight_manager.h"
#include "creature/stalker_movement_manager_smart_cover.h"
#include "base/movement_manager_space.h"
#include "base/detail_path_manager_space.h"
#include "creature/ai/monsters/basemonster/base_monster.h"
#include "base/trade_terms.h"
#include "script/script_ini_file.h"
#include "object/script_hit.h"
#include "creature/sound_player.h"
#include "level/space_restriction_manager.h"
//Alundaio
#include "item/Artefact.h"
#include "object/CharacterPhysicsSupport.h"
#include "item/eatable_item.h"
#include "xrScriptEngine/script_callback_ex.h"
#include "xrEngine/Feel_Touch.h"
#include "item/WeaponAmmo.h"
#include "item/WeaponMagazinedWGrenade.h"
#include "item/Missile.h"
#include "level/level_path_manager.h"
#include "base/abstract_path_manager.h"
#include "base/ai_monster_space.h"
#include "creature/CustomMonster.h"
#include "object/Entity.h"
#include "object/entity_alive.h"
#include "alife/game_location_selector.h"
#include "item/HudItem.h"
#include "item/inventory_item.h"
#include "item/InventoryOwner.h"
#include "object/Level.h"
#include "base/memory_space.h"
#include "creature/movement_manager.h"
#include "creature/object_handler.h"
#include "object/PhysicsShellHolder.h"
#include "level/restricted_object.h"
#include "object/script_entity.h"
#include "base/selection_type.h"
#include "creature/sight_action.h"
#include "base/sight_manager_space.h"
#include "object/space_restrictor.h"
#include "creature/stalker_movement_manager_base.h"
#include "creature/stalker_movement_params.h"
#include "object/triggers/TriggerWorld.h"
#include "base/character_info_defs.h"
#include "base/restriction_space.h"

#ifdef DEBUG
#include "level/level_debug.h"
#endif

//-Alundaio

namespace MemorySpace
{
struct CVisibleObject;
struct CSoundObject;
struct CHitObject;
};

// The positions come as pointers: a script may hand over a vector whose object luabind no longer holds, and a reference
// to it was a null one (the 1.6.3 level-change crash in CCoverEvaluatorCloseToEnemy::setup). No position, no cover.
const CCoverPoint* CScriptGameObject::best_cover(const Fvector* position, const Fvector* enemy_position, float radius,
    float min_enemy_distance, float max_enemy_distance)
{
    CAI_Stalker* stalker = smart_cast<CAI_Stalker*>(&object());
    if (!stalker)
    {
        GEnv.ScriptEngine->script_log(LuaMessageType::Error, "CGameObject : cannot access class member best_cover!");
        return (nullptr);
    }
    // The evaluators die in net_Destroy while a script planner may still hold the wrapper
    // through a level change - the last scheduled think arrives after the object is gone.
    if (!stalker->m_ce_best)
    {
        GEnv.ScriptEngine->script_log(
            LuaMessageType::Error, "CGameObject : best_cover on a destroyed object [%s]!", object().cName().c_str());
        return (nullptr);
    }
    if (!position || !enemy_position)
    {
        GEnv.ScriptEngine->script_log(
            LuaMessageType::Error, "CGameObject : best_cover without a position [%s]!", object().cName().c_str());
        return (nullptr);
    }
    stalker->m_ce_best->setup(*enemy_position, min_enemy_distance, max_enemy_distance, 0.f);
    const CCoverPoint* point = ai().cover_manager().best_cover(*position, radius, *stalker->m_ce_best);
    return (point);
}

const CCoverPoint* CScriptGameObject::safe_cover(const Fvector* position, float radius, float min_distance)
{
    CAI_Stalker* stalker = smart_cast<CAI_Stalker*>(&object());
    if (!stalker)
    {
        GEnv.ScriptEngine->script_log(LuaMessageType::Error, "CGameObject : cannot access class member best_cover!");
        return (nullptr);
    }
    if (!stalker->m_ce_safe)
    {
        GEnv.ScriptEngine->script_log(
            LuaMessageType::Error, "CGameObject : safe_cover on a destroyed object [%s]!", object().cName().c_str());
        return (nullptr);
    }
    if (!position)
    {
        GEnv.ScriptEngine->script_log(
            LuaMessageType::Error, "CGameObject : safe_cover without a position [%s]!", object().cName().c_str());
        return (nullptr);
    }
    stalker->m_ce_safe->setup(min_distance);
    const CCoverPoint* point = ai().cover_manager().best_cover(*position, radius, *stalker->m_ce_safe);
    return (point);
}

const xr_vector<MemorySpace::CVisibleObject>& CScriptGameObject::memory_visible_objects() const
{
    CCustomMonster* monster = smart_cast<CCustomMonster*>(&object());
    if (!monster)
    {
        GEnv.ScriptEngine->script_log(
            LuaMessageType::Error, "CGameObject : cannot access class member memory_visible_objects!");
        static const xr_vector<MemorySpace::CVisibleObject> nothing;
        return nothing;
    }
    monster->memory().forget_lost();
    // [ai:know] begin memory_visible_objects
    if (const auto* known = DaAi::Know::script_visible_objects(*monster))
        return *known;
    // [ai:know] end memory_visible_objects
    return (monster->memory().visual().objects());
}

const xr_vector<MemorySpace::CSoundObject>& CScriptGameObject::memory_sound_objects() const
{
    CCustomMonster* monster = smart_cast<CCustomMonster*>(&object());
    if (!monster)
    {
        GEnv.ScriptEngine->script_log(
            LuaMessageType::Error, "CGameObject : cannot access class member memory_sound_objects!");
        static const xr_vector<MemorySpace::CSoundObject> nothing;
        return nothing;
    }
    monster->memory().forget_lost();
    // [ai:know] begin memory_sound_objects
    if (const auto* known = DaAi::Know::script_sound_objects(*monster))
        return *known;
    // [ai:know] end memory_sound_objects
    return (monster->memory().sound().objects());
}

const xr_vector<MemorySpace::CHitObject>& CScriptGameObject::memory_hit_objects() const
{
    CCustomMonster* monster = smart_cast<CCustomMonster*>(&object());
    if (!monster)
    {
        GEnv.ScriptEngine->script_log(
            LuaMessageType::Error, "CGameObject : cannot access class member memory_hit_objects!");
        static const xr_vector<MemorySpace::CHitObject> nothing;
        return nothing;
    }
    monster->memory().forget_lost();
    // [ai:know] begin memory_hit_objects
    if (const auto* known = DaAi::Know::script_hit_objects(*monster))
        return *known;
    // [ai:know] end memory_hit_objects
    return (monster->memory().hit().objects());
}

void CScriptGameObject::ChangeTeam(u8 team, u8 squad, u8 group)
{
    CCustomMonster* custom_monster = smart_cast<CCustomMonster*>(&object());
    if (!custom_monster)
        GEnv.ScriptEngine->script_log(
            LuaMessageType::Error, "CCustomMonster: cannot access class member ChangeTeam!");
    else
        custom_monster->ChangeTeam(team, squad, group);
}

void CScriptGameObject::SetVisualMemoryEnabled(bool enabled)
{
    CCustomMonster* custom_monster = smart_cast<CCustomMonster*>(&object());
    if (!custom_monster)
        GEnv.ScriptEngine->script_log(
            LuaMessageType::Error, "CCustomMonster: cannot access class member ChangeTeam!");
    else
        custom_monster->memory().visual().enable(enabled);
}

CScriptGameObject* CScriptGameObject::GetEnemy() const
{
    CCustomMonster* l_tpCustomMonster = smart_cast<CCustomMonster*>(&object());
    if (l_tpCustomMonster && l_tpCustomMonster->g_Alive())
    {
        if (l_tpCustomMonster->GetCurrentEnemy() && !l_tpCustomMonster->GetCurrentEnemy()->getDestroy())
            return (l_tpCustomMonster->GetCurrentEnemy()->lua_game_object());
        else
            return (nullptr);
    }
    else
    {
        GEnv.ScriptEngine->script_log(
            LuaMessageType::Error, "CScriptGameObject : cannot access class member GetEnemy!");
        return (nullptr);
    }
}

CScriptGameObject* CScriptGameObject::GetCorpse() const
{
    CCustomMonster* l_tpCustomMonster = smart_cast<CCustomMonster*>(&object());
    if (l_tpCustomMonster)
        if (l_tpCustomMonster->GetCurrentCorpse() && !l_tpCustomMonster->GetCurrentCorpse()->getDestroy())
            return (l_tpCustomMonster->GetCurrentCorpse()->lua_game_object());
        else
            return (nullptr);
    else
    {
        GEnv.ScriptEngine->script_log(
            LuaMessageType::Error, "CScriptGameObject : cannot access class member GetCorpse!");
        return (nullptr);
    }
}

bool CScriptGameObject::CheckTypeVisibility(const char* section_name)
{
    CCustomMonster* l_tpCustomMonster = smart_cast<CCustomMonster*>(&object());
    if (l_tpCustomMonster)
        return (l_tpCustomMonster->CheckTypeVisibility(section_name));
    else
    {
        GEnv.ScriptEngine->script_log(
            LuaMessageType::Error, "CScriptGameObject : cannot access class member CheckTypeVisibility!");
        return (false);
    }
}

CScriptGameObject* CScriptGameObject::GetCurrentWeapon() const
{
    CAI_Stalker* l_tpStalker = smart_cast<CAI_Stalker*>(&object());
    if (!l_tpStalker)
    {
        GEnv.ScriptEngine->script_log(
            LuaMessageType::Error, "CAI_Stalker : cannot access class member GetCurrentWeapon!");
        return (nullptr);
    }
    CGameObject* current_weapon = l_tpStalker->GetCurrentWeapon();
    return (current_weapon ? current_weapon->lua_game_object() : nullptr);
}

void CScriptGameObject::deadbody_closed(bool status)
{
    CInventoryOwner* inventoryOwner = smart_cast<CInventoryOwner*>(&object());
    if (!inventoryOwner)
    {
        GEnv.ScriptEngine->script_log(
            LuaMessageType::Error, "CInventoryOwner : cannot access class member deadbody_closed!");
        return;
    }
    inventoryOwner->deadbody_closed(status);
}

bool CScriptGameObject::deadbody_closed_status()
{
    CInventoryOwner* inventoryOwner = smart_cast<CInventoryOwner*>(&object());
    if (!inventoryOwner)
    {
        GEnv.ScriptEngine->script_log(
            LuaMessageType::Error, "CInventoryOwner : cannot access class member deadbody_closed_status!");
        return (false);
    }
    return inventoryOwner->deadbody_closed_status();
}

void CScriptGameObject::can_select_weapon(bool status)
{
    CAI_Stalker* stalker = smart_cast<CAI_Stalker*>(&object());
    if (!stalker)
    {
        GEnv.ScriptEngine->script_log(
            LuaMessageType::Error, "CAI_Stalker : cannot access class member can_select_weapon!");
        return;
    }
    stalker->can_select_weapon(status);
}

bool CScriptGameObject::can_select_weapon() const
{
    CAI_Stalker* stalker = smart_cast<CAI_Stalker*>(&object());
    if (!stalker)
    {
        GEnv.ScriptEngine->script_log(
            LuaMessageType::Error, "CAI_Stalker : cannot access class member can_select_weapon!");
        return (false);
    }
    return stalker->can_select_weapon();
}

void CScriptGameObject::deadbody_can_take(bool status)
{
    CInventoryOwner* inventoryOwner = smart_cast<CInventoryOwner*>(&object());
    if (!inventoryOwner)
    {
        GEnv.ScriptEngine->script_log(
            LuaMessageType::Error, "CInventoryOwner : cannot access class member deadbody_can_take!");
        return;
    }
    inventoryOwner->deadbody_can_take(status);
}

bool CScriptGameObject::deadbody_can_take_status()
{
    CInventoryOwner* inventoryOwner = smart_cast<CInventoryOwner*>(&object());
    if (!inventoryOwner)
    {
        GEnv.ScriptEngine->script_log(
            LuaMessageType::Error, "CInventoryOwner : cannot access class member deadbody_can_take_status!");
        return (false);
    }
    return inventoryOwner->deadbody_can_take_status();
}
#include "item/CustomOutfit.h"

CScriptGameObject* CScriptGameObject::GetCurrentOutfit() const
{
    CInventoryOwner* inventoryOwner = smart_cast<CInventoryOwner*>(&object());
    if (!inventoryOwner)
    {
        GEnv.ScriptEngine->script_log(
            LuaMessageType::Error, "CInventoryOwner : cannot access class member GetCurrentOutfit!");
        return (nullptr);
    }
    CGameObject* current_equipment = inventoryOwner->GetOutfit();
    return (current_equipment ? current_equipment->lua_game_object() : nullptr);
}

float CScriptGameObject::GetCurrentOutfitProtection(int hit_type)
{
    CInventoryOwner* inventoryOwner = smart_cast<CInventoryOwner*>(&object());
    if (!inventoryOwner)
    {
        GEnv.ScriptEngine->script_log(
            LuaMessageType::Error, "CInventoryOwner : cannot access class member GetCurrentOutfitProtection!");
        return (0);
    }
    CGameObject* current_equipment = inventoryOwner->GetOutfit();
    const CCustomOutfit* o = smart_cast<CCustomOutfit*>(current_equipment);
    if (!o)
        return 0.0f;

    return script_hit_type_known("CInventoryOwner : GetCurrentOutfitProtection", hit_type) ?
        o->GetDefHitTypeProtection(ALife::EHitType(hit_type)) : 0.f;
}

CScriptGameObject* CScriptGameObject::GetFood() const
{
    CAI_Stalker* l_tpStalker = smart_cast<CAI_Stalker*>(&object());
    if (!l_tpStalker)
    {
        GEnv.ScriptEngine->script_log(LuaMessageType::Error, "CAI_Stalker : cannot access class member GetFood!");
        return (nullptr);
    }
    CGameObject* food = l_tpStalker->GetFood() ? &l_tpStalker->GetFood()->object() : nullptr;
    return (food ? food->lua_game_object() : nullptr);
}

CScriptGameObject* CScriptGameObject::GetMedikit() const
{
    CAI_Stalker* l_tpStalker = smart_cast<CAI_Stalker*>(&object());
    if (!l_tpStalker)
    {
        GEnv.ScriptEngine->script_log(
            LuaMessageType::Error, "CAI_Stalker : cannot access class member GetCurrentWeapon!");
        return (nullptr);
    }
    CGameObject* medikit = l_tpStalker->GetMedikit() ? &l_tpStalker->GetMedikit()->object() : nullptr;
    return (medikit ? medikit->lua_game_object() : nullptr);
}

LPCSTR CScriptGameObject::GetPatrolPathName()
{
    CAI_Stalker* stalker = smart_cast<CAI_Stalker*>(&object());
    if (!stalker)
    {
        CScriptEntity* script_monster = smart_cast<CScriptEntity*>(&object());
        if (!script_monster)
        {
            GEnv.ScriptEngine->script_log(
                LuaMessageType::Error, "CGameObject : cannot access class member GetPatrolPathName!");
            return ("");
        }
        else
            return (script_monster->GetPatrolPathName());
    }
    else
        return (stalker->movement().patrol().path_name().c_str());
}

void CScriptGameObject::add_animation(LPCSTR animation, bool hand_usage, bool use_movement_controller)
{
    CAI_Stalker* stalker = smart_cast<CAI_Stalker*>(&object());
    if (!stalker)
    {
        GEnv.ScriptEngine->script_log(
            LuaMessageType::Error, "CGameObject : cannot access class member add_animation!");
        return;
    }

    if (stalker->movement().current_params().cover())
    {
        GEnv.ScriptEngine->script_log(LuaMessageType::Error,
            "Cannot add animation [%s]: object [%s] is in smart_cover!", animation, stalker->cName().c_str());
    }

    if (stalker->animation().global_selector())
    {
        GEnv.ScriptEngine->script_log(LuaMessageType::Error,
            "Cannot add animation [%s]: global selector is set for object [%s], in_smart_cover returned [%s]!",
            animation, stalker->cName().c_str(), in_smart_cover() ? "true" : "false");
        return;
    }

    stalker->animation().add_script_animation(animation, hand_usage, use_movement_controller);
}

void CScriptGameObject::add_animation(
    LPCSTR animation, bool hand_usage, Fvector position, Fvector rotation, bool local_animation)
{
    CAI_Stalker* stalker = smart_cast<CAI_Stalker*>(&object());
    if (!stalker)
    {
        GEnv.ScriptEngine->script_log(
            LuaMessageType::Error, "CGameObject : cannot access class member add_animation!");
        return;
    }

    if (stalker->movement().current_params().cover())
    {
        GEnv.ScriptEngine->script_log(LuaMessageType::Error,
            "Cannot add animation [%s]: object [%s] is in smart_cover!", animation, stalker->cName().c_str());
    }

    if (stalker->animation().global_selector())
    {
        GEnv.ScriptEngine->script_log(LuaMessageType::Error,
            "Cannot add animation [%s]: global selector is set for object [%s], in_smart_cover returned [%s]!",
            animation, stalker->cName().c_str(), in_smart_cover() ? "true" : "false");
        return;
    }

    stalker->animation().add_script_animation(animation, hand_usage, position, rotation, local_animation);
}

void CScriptGameObject::clear_animations()
{
    CAI_Stalker* stalker = smart_cast<CAI_Stalker*>(&object());
    if (!stalker)
    {
        GEnv.ScriptEngine->script_log(
            LuaMessageType::Error, "CGameObject : cannot access class member clear_animations!");
        return;
    }
    stalker->animation().clear_script_animations();
}

int CScriptGameObject::animation_count() const
{
    CAI_Stalker* stalker = smart_cast<CAI_Stalker*>(&object());
    if (!stalker)
    {
        GEnv.ScriptEngine->script_log(
            LuaMessageType::Error, "CGameObject : cannot access class member clear_animations!");
        return (-1);
    }
    return ((int)stalker->animation().script_animations().size());
}

Flags32 CScriptGameObject::get_actor_relation_flags() const
{
    CAI_Stalker* stalker = smart_cast<CAI_Stalker*>(&object());
    THROW(stalker);

    return stalker->m_actor_relation_flags;
}

void CScriptGameObject::set_actor_relation_flags(Flags32 flags)
{
    CAI_Stalker* stalker = smart_cast<CAI_Stalker*>(&object());
    THROW(stalker);
    stalker->m_actor_relation_flags = flags;
}

void CScriptGameObject::set_patrol_path(
    LPCSTR path_name, const EPatrolStartType patrol_start_type, const EPatrolRouteType patrol_route_type, bool random)
{
    CAI_Stalker* stalker = smart_cast<CAI_Stalker*>(&object());
    if (!stalker)
        GEnv.ScriptEngine->script_log(LuaMessageType::Error, "CAI_Stalker : cannot access class member movement!");
    else
    {
        const bool start_known = script_value_known("CAI_Stalker : start of set_patrol_path", patrol_start_type,
            { ePatrolStartTypeFirst, ePatrolStartTypeLast, ePatrolStartTypeNearest, ePatrolStartTypePoint,
                ePatrolStartTypeNext });
        const bool route_known = script_value_known("CAI_Stalker : route of set_patrol_path", patrol_route_type,
            { ePatrolRouteTypeStop, ePatrolRouteTypeContinue });
        stalker->movement().patrol().set_path(path_name, start_known ? patrol_start_type : ePatrolStartTypeNearest,
            route_known ? patrol_route_type : ePatrolRouteTypeContinue, random);
    }
}

void CScriptGameObject::inactualize_patrol_path()
{
    CAI_Stalker* stalker = smart_cast<CAI_Stalker*>(&object());
    if (!stalker)
        GEnv.ScriptEngine->script_log(LuaMessageType::Error, "CAI_Stalker : cannot access class member movement!");
    else
        stalker->movement().patrol().make_inactual();
}

void CScriptGameObject::inactualize_level_path()
{
    CAI_Stalker* stalker = smart_cast<CAI_Stalker*>(&object());
    if (!stalker)
        GEnv.ScriptEngine->script_log(LuaMessageType::Error, "CAI_Stalker : cannot access class member movement!");
    else
        stalker->movement().level_path().make_inactual();
}

void CScriptGameObject::inactualize_game_path()
{
    CAI_Stalker* stalker = smart_cast<CAI_Stalker*>(&object());
    if (!stalker)
        GEnv.ScriptEngine->script_log(LuaMessageType::Error, "CAI_Stalker : cannot access class member movement!");
    else
        stalker->movement().game_path().make_inactual();
}

void CScriptGameObject::set_dest_level_vertex_id(u32 level_vertex_id)
{
    CAI_Stalker* stalker = smart_cast<CAI_Stalker*>(&object());
    if (!stalker)
        GEnv.ScriptEngine->script_log(
            LuaMessageType::Error, "CAI_Stalker : cannot access class member set_dest_level_vertex_id!");
    else
    {
        if (!ai().level_graph().valid_vertex_id(level_vertex_id))
        {
#ifdef DEBUG
            GEnv.ScriptEngine->script_log(LuaMessageType::Error,
                "CAI_Stalker : invalid vertex id being setup by action %s!",
                stalker->brain().CStalkerPlanner::current_action().m_action_name);
#endif
            return;
        }
        if (!stalker->movement().restrictions().accessible(level_vertex_id))
        {
            GEnv.ScriptEngine->script_log(LuaMessageType::Error,
                "! you are trying to setup destination for the stalker %s, which is not accessible by its restrictors "
                "in[%s] out[%s]",
                stalker->cName().c_str(), stalker->movement().restrictions().in_restrictions().c_str(),
                stalker->movement().restrictions().out_restrictions().c_str());
            return;
        }
        stalker->movement().set_level_dest_vertex(level_vertex_id);
    }
}

void CScriptGameObject::set_dest_game_vertex_id(GameGraph::_GRAPH_ID game_vertex_id)
{
    CAI_Stalker* stalker = smart_cast<CAI_Stalker*>(&object());
    if (!stalker)
        GEnv.ScriptEngine->script_log(
            LuaMessageType::Error, "CAI_Stalker : cannot access class member set_dest_game_vertex_id!");
    else
    {
        if (!ai().game_graph().valid_vertex_id(game_vertex_id))
        {
#ifdef DEBUG
            GEnv.ScriptEngine->script_log(LuaMessageType::Error,
                "CAI_Stalker : invalid vertex id being setup by action %s!",
                stalker->brain().CStalkerPlanner::current_action().m_action_name);
#endif
            return;
        }
        stalker->movement().set_game_dest_vertex(game_vertex_id);
    }
}
void CScriptGameObject::set_movement_selection_type(ESelectionType selection_type)
{
    CAI_Stalker* stalker = smart_cast<CAI_Stalker*>(&object());
    if (!stalker)
        GEnv.ScriptEngine->script_log(
            LuaMessageType::Error, "CAI_Stalker : cannot access class member set_movement_selection_type!");
    else if (script_value_known("CAI_Stalker : set_movement_selection_type", selection_type,
                 { eSelectionTypeMask, eSelectionTypeRandomBranching }))
        stalker->movement().game_selector().set_selection_type(selection_type);
}

CHARACTER_RANK_VALUE CScriptGameObject::GetRank()
{
    CAI_Stalker* stalker = smart_cast<CAI_Stalker*>(&object());
    if (!stalker)
    {
        GEnv.ScriptEngine->script_log(LuaMessageType::Error, "CAI_Stalker : cannot access class member GetRank!");
        return (CHARACTER_RANK_VALUE(0));
    }
    else
        return (stalker->Rank());
}

void CScriptGameObject::set_desired_position()
{
    CAI_Stalker* stalker = smart_cast<CAI_Stalker*>(&object());
    if (!stalker)
        GEnv.ScriptEngine->script_log(LuaMessageType::Error, "CAI_Stalker : cannot access class member movement!");
    else
        stalker->movement().set_desired_position(nullptr);
}

void CScriptGameObject::set_desired_position(const Fvector* desired_position)
{
    CAI_Stalker* stalker = smart_cast<CAI_Stalker*>(&object());
    if (!stalker)
        GEnv.ScriptEngine->script_log(LuaMessageType::Error, "CAI_Stalker : cannot access class member movement!");
    else
    {
        THROW2(desired_position || stalker->movement().restrictions().accessible(*desired_position), stalker->cName().c_str());
        stalker->movement().set_desired_position(desired_position);
    }
}

void CScriptGameObject::set_desired_direction()
{
    CAI_Stalker* stalker = smart_cast<CAI_Stalker*>(&object());
    if (!stalker)
        GEnv.ScriptEngine->script_log(LuaMessageType::Error, "CAI_Stalker : cannot access class member movement!");
    else
        stalker->movement().set_desired_direction(nullptr);
}

void CScriptGameObject::set_desired_direction(const Fvector* desired_direction)
{
    CAI_Stalker* stalker = smart_cast<CAI_Stalker*>(&object());
    if (!stalker)
        GEnv.ScriptEngine->script_log(LuaMessageType::Error, "CAI_Stalker : cannot access class member movement!");
    else
    {
        if (fsimilar(desired_direction->magnitude(), 0.f))
            GEnv.ScriptEngine->script_log(LuaMessageType::Error,
                "CAI_Stalker : [%s] set_desired_direction - you passed zero direction!", stalker->cName().c_str());
        else {
            if (!fsimilar(desired_direction->magnitude(), 1.f))
                GEnv.ScriptEngine->script_log(LuaMessageType::Error,
                    "CAI_Stalker : [%s] set_desired_direction - you passed non-normalized direction!",
                    stalker->cName().c_str());
        }

        Fvector direction = *desired_direction;
        direction.normalize_safe();
        stalker->movement().set_desired_direction(&direction);
    }
}

void CScriptGameObject::set_body_state(EBodyState body_state)
{
    CAI_Stalker* stalker = smart_cast<CAI_Stalker*>(&object());
    if (!stalker)
        GEnv.ScriptEngine->script_log(LuaMessageType::Error, "CAI_Stalker : cannot access class member movement!");
    else if (script_value_known("CAI_Stalker : set_body_state", body_state, { eBodyStateCrouch, eBodyStateStand }))
        stalker->movement().set_body_state(body_state);
}

void CScriptGameObject::set_movement_type(EMovementType movement_type)
{
    CAI_Stalker* stalker = smart_cast<CAI_Stalker*>(&object());
    if (!stalker)
        GEnv.ScriptEngine->script_log(LuaMessageType::Error, "CAI_Stalker : cannot access class member movement!");
    else if (script_value_known("CAI_Stalker : set_movement_type", movement_type,
                 { eMovementTypeWalk, eMovementTypeRun, eMovementTypeStand }))
        stalker->movement().set_movement_type(movement_type);
}

void CScriptGameObject::set_mental_state(EMentalState mental_state)
{
    CAI_Stalker* stalker = smart_cast<CAI_Stalker*>(&object());
    if (!stalker)
        GEnv.ScriptEngine->script_log(LuaMessageType::Error, "CAI_Stalker : cannot access class member movement!");
    else if (script_value_known("CAI_Stalker : set_mental_state", mental_state,
                 { eMentalStateDanger, eMentalStateFree, eMentalStatePanic }))
        stalker->movement().set_mental_state(mental_state);
}

void CScriptGameObject::set_path_type(MovementManager::EPathType path_type)
{
    CAI_Stalker* stalker = smart_cast<CAI_Stalker*>(&object());
    if (!stalker)
        GEnv.ScriptEngine->script_log(LuaMessageType::Error, "CAI_Stalker : cannot access class member movement!");
    else if (script_value_known("CAI_Stalker : set_path_type", path_type,
                 { MovementManager::ePathTypeGamePath, MovementManager::ePathTypeLevelPath,
                     MovementManager::ePathTypePatrolPath, MovementManager::ePathTypeNoPath }))
        stalker->movement().set_path_type(path_type);
}

void CScriptGameObject::set_detail_path_type(DetailPathManager::EDetailPathType detail_path_type)
{
    CAI_Stalker* stalker = smart_cast<CAI_Stalker*>(&object());
    if (!stalker)
        GEnv.ScriptEngine->script_log(LuaMessageType::Error, "CAI_Stalker : cannot access class member movement!");
    else if (script_value_known("CAI_Stalker : set_detail_path_type", detail_path_type,
                 { DetailPathManager::eDetailPathTypeSmooth, DetailPathManager::eDetailPathTypeSmoothDodge,
                     DetailPathManager::eDetailPathTypeSmoothCriteria }))
        stalker->movement().set_detail_path_type(detail_path_type);
}

MonsterSpace::EBodyState CScriptGameObject::body_state() const
{
    CAI_Stalker* stalker = smart_cast<CAI_Stalker*>(&object());
    if (!stalker)
    {
        GEnv.ScriptEngine->script_log(LuaMessageType::Error, "CAI_Stalker : cannot access class member body_state!");
        return (MonsterSpace::eBodyStateStand);
    }
    return (stalker->movement().body_state());
}

MonsterSpace::EBodyState CScriptGameObject::target_body_state() const
{
    CAI_Stalker* stalker = smart_cast<CAI_Stalker*>(&object());
    if (!stalker)
    {
        GEnv.ScriptEngine->script_log(LuaMessageType::Error, "CAI_Stalker : cannot access class member body_state!");
        return (MonsterSpace::eBodyStateStand);
    }
    return (stalker->movement().target_body_state());
}

MonsterSpace::EMovementType CScriptGameObject::movement_type() const
{
    CAI_Stalker* stalker = smart_cast<CAI_Stalker*>(&object());
    if (!stalker)
    {
        GEnv.ScriptEngine->script_log(
            LuaMessageType::Error, "CAI_Stalker : cannot access class member movement_type!");
        return (MonsterSpace::eMovementTypeStand);
    }
    return (stalker->movement().movement_type());
}

MonsterSpace::EMovementType CScriptGameObject::target_movement_type() const
{
    CAI_Stalker* stalker = smart_cast<CAI_Stalker*>(&object());
    if (!stalker)
    {
        GEnv.ScriptEngine->script_log(
            LuaMessageType::Error, "CAI_Stalker : cannot access class member target_movement_type!");
        return (MonsterSpace::eMovementTypeStand);
    }
    return (stalker->movement().target_movement_type());
}

MonsterSpace::EMentalState CScriptGameObject::mental_state() const
{
    CAI_Stalker* stalker = smart_cast<CAI_Stalker*>(&object());
    if (!stalker)
    {
        GEnv.ScriptEngine->script_log(
            LuaMessageType::Error, "CAI_Stalker : cannot access class member mental_state!");
        return (MonsterSpace::eMentalStateDanger);
    }
    return (stalker->movement().mental_state());
}

MonsterSpace::EMentalState CScriptGameObject::target_mental_state() const
{
    CAI_Stalker* stalker = smart_cast<CAI_Stalker*>(&object());
    if (!stalker)
    {
        GEnv.ScriptEngine->script_log(
            LuaMessageType::Error, "CAI_Stalker : cannot access class member mental_state!");
        return (MonsterSpace::eMentalStateDanger);
    }
    return (stalker->movement().target_mental_state());
}

MovementManager::EPathType CScriptGameObject::path_type() const
{
    CAI_Stalker* stalker = smart_cast<CAI_Stalker*>(&object());
    if (!stalker)
    {
        GEnv.ScriptEngine->script_log(LuaMessageType::Error, "CAI_Stalker : cannot access class member path_type!");
        return (MovementManager::ePathTypeNoPath);
    }
    return (stalker->movement().path_type());
}

DetailPathManager::EDetailPathType CScriptGameObject::detail_path_type() const
{
    CAI_Stalker* stalker = smart_cast<CAI_Stalker*>(&object());
    if (!stalker)
    {
        GEnv.ScriptEngine->script_log(
            LuaMessageType::Error, "CAI_Stalker : cannot access class member detail_path_type!");
        return (DetailPathManager::eDetailPathTypeSmooth);
    }
    return (DetailPathManager::eDetailPathTypeSmooth);
}

void CScriptGameObject::set_sight(SightManager::ESightType sight_type, Fvector* vector3d, u32 dwLookOverDelay)
{
    CAI_Stalker* stalker = smart_cast<CAI_Stalker*>(&object());
    if (!stalker)
    {
        GEnv.ScriptEngine->script_log(LuaMessageType::Error, "CSightManager : cannot access class member set_sight!");
    }
    else if (script_sight_known("CSightManager : set_sight", sight_type))
    {
        const bool check_for_norm = sight_type == SightManager::eSightTypeDirection && vector3d;
        if (check_for_norm)
        {
            if (_abs(vector3d->magnitude() - 1.f) > .01f)
            {
                VERIFY2(false, make_string("non-normalized direction passed [%f][%f][%f]", VPUSH(*vector3d)));
                vector3d->normalize();
            }
        }

        stalker->sight().setup(sight_type, vector3d);
    }
}

void CScriptGameObject::set_sight(SightManager::ESightType sight_type, bool torso_look, bool path)
{
    CAI_Stalker* stalker = smart_cast<CAI_Stalker*>(&object());
    if (!stalker)
        GEnv.ScriptEngine->script_log(LuaMessageType::Error, "CSightManager : cannot access class member set_sight!");
    else if (script_sight_known("CSightManager : set_sight", sight_type))
        stalker->sight().setup(sight_type, torso_look, path);
}

void CScriptGameObject::set_sight(SightManager::ESightType sight_type, Fvector& vector3d, bool torso_look = false)
{
    CAI_Stalker* stalker = smart_cast<CAI_Stalker*>(&object());

    if (!stalker)
    {
        GEnv.ScriptEngine->script_log(LuaMessageType::Error, "CSightManager : cannot access class member set_sight!");
    }
    else if (script_sight_known("CSightManager : set_sight", sight_type))
    {
        const bool check_for_norm = sight_type == SightManager::eSightTypeDirection;
        if (check_for_norm)
        {
            if (_abs(vector3d.magnitude() - 1.f) > .01f)
            {
                VERIFY2(false, make_string("non-normalized direction passed [%f][%f][%f]", VPUSH(vector3d)));
                vector3d.normalize();
            }
        }

        stalker->sight().setup(sight_type, vector3d, torso_look);
    }
}

void CScriptGameObject::set_sight(SightManager::ESightType sight_type, Fvector* vector3d)
{
    CAI_Stalker* stalker = smart_cast<CAI_Stalker*>(&object());
    if (!stalker)
    {
        GEnv.ScriptEngine->script_log(LuaMessageType::Error, "CSightManager : cannot access class member set_sight!");
    }
    else if (script_sight_known("CSightManager : set_sight", sight_type))
    {
        const bool check_for_norm = sight_type == SightManager::eSightTypeDirection && vector3d;
        if (check_for_norm)
        {
            if (_abs(vector3d->magnitude() - 1.f) > .01f)
            {
                VERIFY2(false, make_string("non-normalized direction passed [%f][%f][%f]", VPUSH(*vector3d)));
                vector3d->normalize();
            }
        }

        stalker->sight().setup(sight_type, vector3d);
    }
}

void CScriptGameObject::set_sight(CScriptGameObject* object_to_look)
{
    CAI_Stalker* stalker = smart_cast<CAI_Stalker*>(&object());
    if (!stalker)
        GEnv.ScriptEngine->script_log(LuaMessageType::Error, "CSightManager : cannot access class member set_sight!");
    else
        stalker->sight().setup(&object_to_look->object());
}

void CScriptGameObject::set_sight(CScriptGameObject* object_to_look, bool torso_look)
{
    CAI_Stalker* stalker = smart_cast<CAI_Stalker*>(&object());
    if (!stalker)
        GEnv.ScriptEngine->script_log(LuaMessageType::Error, "CSightManager : cannot access class member set_sight!");
    else
        stalker->sight().setup(&object_to_look->object(), torso_look);
}

void CScriptGameObject::set_sight(CScriptGameObject* object_to_look, bool torso_look, bool fire_object)
{
    CAI_Stalker* stalker = smart_cast<CAI_Stalker*>(&object());
    if (!stalker)
        GEnv.ScriptEngine->script_log(LuaMessageType::Error, "CSightManager : cannot access class member set_sight!");
    else
        stalker->sight().setup(&object_to_look->object(), torso_look, fire_object);
}

void CScriptGameObject::set_sight(CScriptGameObject* object_to_look, bool torso_look, bool fire_object, bool no_pitch)
{
    CAI_Stalker* stalker = smart_cast<CAI_Stalker*>(&object());
    if (!stalker)
        GEnv.ScriptEngine->script_log(LuaMessageType::Error, "CSightManager : cannot access class member set_sight!");
    else
        stalker->sight().setup(CSightAction(&object_to_look->object(), torso_look, fire_object, no_pitch));
}

// CAI_Stalker
//////////////////////////////////////////////////////////////////////////
//////////////////////////////////////////////////////////////////////////
//////////////////////////////////////////////////////////////////////////

u32 CScriptGameObject::GetInventoryObjectCount() const
{
    CInventoryOwner* l_tpInventoryOwner = smart_cast<CInventoryOwner*>(&object());
    if (l_tpInventoryOwner)
        return (l_tpInventoryOwner->inventory().dwfGetObjectCount());
    else
    {
        GEnv.ScriptEngine->script_log(
            LuaMessageType::Error, "CScriptGameObject : cannot access class member obj_count!");
        return (0);
    }
}

CScriptGameObject* CScriptGameObject::GetActiveItem()
{
    CInventoryOwner* l_tpInventoryOwner = smart_cast<CInventoryOwner*>(&object());
    if (l_tpInventoryOwner)
        if (l_tpInventoryOwner->inventory().ActiveItem())
            return (l_tpInventoryOwner->inventory().ActiveItem()->object().lua_game_object());
        else
            return (nullptr);
    else
    {
        GEnv.ScriptEngine->script_log(
            LuaMessageType::Error, "CScriptGameObject : cannot access class member active_item!");
        return (nullptr);
    }
}

CScriptGameObject* CScriptGameObject::GetObjectByName(LPCSTR caObjectName) const
{
    CInventoryOwner* l_tpInventoryOwner = smart_cast<CInventoryOwner*>(&object());
    if (l_tpInventoryOwner)
    {
        CInventoryItem* l_tpInventoryItem = l_tpInventoryOwner->inventory().GetItemFromInventory(caObjectName);
        // Nothing of that name loose - so ask whether one is standing in a container in the
        // rucksack. An artefact put into a container is not held by it, it IS it: the two
        // objects become one whose section is the two names joined, which is why a quest could
        // not see an artefact that was plainly in the bag. See da_artefact_container.h. The
        // loose one always wins, because it is what the exact lookup above just tried.
        if (!l_tpInventoryItem)
            l_tpInventoryItem = da_af_container::find_in_ruck(l_tpInventoryOwner->inventory(), caObjectName);
        CGameObject* l_tpGameObject = smart_cast<CGameObject*>(l_tpInventoryItem);
        if (!l_tpGameObject)
            return (nullptr);
        else
            return (l_tpGameObject->lua_game_object());
    }
    else
    {
        GEnv.ScriptEngine->script_log(
            LuaMessageType::Error, "CScriptGameObject : cannot access class member object!");
        return (nullptr);
    }
}

CScriptGameObject* CScriptGameObject::GetObjectByIndex(int iIndex) const
{
    CInventoryOwner* l_tpInventoryOwner = smart_cast<CInventoryOwner*>(&object());
    if (l_tpInventoryOwner)
    {
        CInventoryItem* l_tpInventoryItem = l_tpInventoryOwner->inventory().tpfGetObjectByIndex(iIndex);
        CGameObject* l_tpGameObject = smart_cast<CGameObject*>(l_tpInventoryItem);
        if (!l_tpGameObject)
            return (nullptr);
        else
            return (l_tpGameObject->lua_game_object());
    }
    else
    {
        GEnv.ScriptEngine->script_log(
            LuaMessageType::Error, "CScriptGameObject : cannot access class member object!");
        return (nullptr);
    }
}

bool CScriptGameObject::IsGhost() const { return object().IsGhost(); }

void CScriptGameObject::EnableAnomaly()
{
    CCustomZone* zone = smart_cast<CCustomZone*>(&object());
    THROW(zone);
    zone->ZoneEnable();
}

void CScriptGameObject::DisableAnomaly()
{
    CCustomZone* zone = smart_cast<CCustomZone*>(&object());
    THROW(zone);
    zone->ZoneDisable();
}

float CScriptGameObject::GetAnomalyPower()
{
    CCustomZone* zone = smart_cast<CCustomZone*>(&object());
    THROW(zone);
    return zone->GetMaxPower();
}

void CScriptGameObject::SetAnomalyPower(float p)
{
    CCustomZone* zone = smart_cast<CCustomZone*>(&object());
    THROW(zone);
    zone->SetMaxPower(p);
}

bool CScriptGameObject::weapon_strapped() const
{
    CAI_Stalker* stalker = smart_cast<CAI_Stalker*>(&object());
    if (!stalker)
    {
        GEnv.ScriptEngine->script_log(
            LuaMessageType::Error, "CScriptGameObject : cannot access class member weapon_strapped!");
        return (false);
    }

    bool const result = stalker->weapon_strapped();
    //	Msg					( "[%6d][%s] weapon_strapped = %s", Device.dwTimeGlobal, stalker->cName().c_str(), result ?
    //"true"
    //: "false" );
    return (result);
}

bool CScriptGameObject::weapon_unstrapped() const
{
    CAI_Stalker* stalker = smart_cast<CAI_Stalker*>(&object());
    if (!stalker)
    {
        GEnv.ScriptEngine->script_log(
            LuaMessageType::Error, "CScriptGameObject : cannot access class member weapon_unstrapped!");
        return (false);
    }
    bool const result = stalker->weapon_unstrapped();
    //	Msg					( "[%6d][%s] weapon_unstrapped = %s", Device.dwTimeGlobal, stalker->cName().c_str(), result
    //?
    //"true" : "false" );
    return (result);
}

bool CScriptGameObject::path_completed() const
{
    CCustomMonster* monster = smart_cast<CCustomMonster*>(&object());
    if (!monster)
    {
        GEnv.ScriptEngine->script_log(
            LuaMessageType::Error, "CScriptGameObject : cannot access class member path_completed!");
        return (false);
    }
    return (monster->movement().path_completed());
}

void CScriptGameObject::patrol_path_make_inactual()
{
    CCustomMonster* monster = smart_cast<CCustomMonster*>(&object());
    if (!monster)
    {
        GEnv.ScriptEngine->script_log(
            LuaMessageType::Error, "CScriptGameObject : cannot access class member patrol_path_make_inactual!");
        return;
    }
    monster->movement().patrol().make_inactual();
}

Fvector CScriptGameObject::head_orientation() const
{
    CAI_Stalker* stalker = smart_cast<CAI_Stalker*>(&object());
    if (!stalker)
    {
        GEnv.ScriptEngine->script_log(
            LuaMessageType::Error, "CScriptGameObject : cannot access class member head_orientation!");
        return (Fvector().set(flt_max, flt_max, flt_max));
    }
    const SRotation& r = stalker->movement().head_orientation().current;
    return (Fvector().setHP(-r.yaw, -r.pitch));
}

void CScriptGameObject::info_add(LPCSTR text)
{
#ifdef DEBUG
    DBG().object_info(&object(), this).add_item(text, color_xrgb(255, 0, 0), 0);
#endif
}

void CScriptGameObject::info_clear()
{
#ifdef DEBUG
    DBG().object_info(&object(), this).clear();
#endif
}

void CScriptGameObject::jump(const Fvector& position, float factor)
{
    CBaseMonster* monster = smart_cast<CBaseMonster*>(&object());
    if (!monster)
    {
        GEnv.ScriptEngine->script_log(
            LuaMessageType::Error, "CScriptGameObject : cannot process jump for not a monster!");
        return;
    }

    monster->jump(position, factor);
}

void CScriptGameObject::make_object_visible_somewhen(CScriptGameObject* object)
{
    CAI_Stalker* stalker = smart_cast<CAI_Stalker*>(&this->object());
    if (!stalker)
    {
        GEnv.ScriptEngine->script_log(
            LuaMessageType::Error, "CAI_Stalker : cannot access class member make_object_visible_somewhen!");
        return;
    }

    CEntityAlive* entity_alive = smart_cast<CEntityAlive*>(&object->object());
    if (!entity_alive)
    {
        GEnv.ScriptEngine->script_log(
            LuaMessageType::Error, "CEntityAlive : cannot access class member make_object_visible_somewhen!");
        return;
    }

    stalker->memory().make_object_visible_somewhen(entity_alive);
}

namespace
{
CInventoryOwner* trading_one(CScriptGameObject& object, pcstr member)
{
    CInventoryOwner* owner = smart_cast<CInventoryOwner*>(&object.object());
    if (!owner)
        GEnv.ScriptEngine->script_log(LuaMessageType::Error, "CInventoryOwner : cannot access class member %s!", member);
    return owner;
}

// The list a section says. A section that is not there leaves the list as it is.
void read_trade_list(TradeList::Ref& list, const CScriptIniFile* ini, pcstr section)
{
    if (ini->section_exist(section))
        list = TradeList::of(ini->r_section(section).Data);
    else
        GEnv.ScriptEngine->script_log(LuaMessageType::Error, "trade: cannot find section %s in %s", section, ini->fname());
}

void set_trade_exponent(std::optional<float>& exponent, float value, pcstr member)
{
    if (std::isfinite(value))
        exponent = value;
    else
        GEnv.ScriptEngine->script_log(LuaMessageType::Error, "CInventoryOwner : %s must be finite!", member);
}
} // namespace

void CScriptGameObject::sell_condition(CScriptIniFile* ini_file, LPCSTR section)
{
    if (CInventoryOwner* owner = trading_one(*this, "sell_condition"))
        read_trade_list(owner->trade_terms().sells, ini_file, section);
}

void CScriptGameObject::sell_condition(float friend_factor, float enemy_factor)
{
    if (CInventoryOwner* owner = trading_one(*this, "sell_condition"))
        owner->trade_terms().sells_for = {friend_factor, enemy_factor};
}

void CScriptGameObject::buy_condition(CScriptIniFile* ini_file, LPCSTR section)
{
    if (CInventoryOwner* owner = trading_one(*this, "buy_condition"))
        read_trade_list(owner->trade_terms().buys, ini_file, section);
}

void CScriptGameObject::buy_condition(float friend_factor, float enemy_factor)
{
    if (CInventoryOwner* owner = trading_one(*this, "buy_condition"))
        owner->trade_terms().buys_for = {friend_factor, enemy_factor};
}

void CScriptGameObject::show_condition(CScriptIniFile* ini_file, LPCSTR section)
{
    if (CInventoryOwner* owner = trading_one(*this, "show_condition"))
        read_trade_list(owner->trade_terms().shows, ini_file, section);
}

void CScriptGameObject::buy_supplies(CScriptIniFile* ini_file, LPCSTR section)
{
    if (CInventoryOwner* owner = trading_one(*this, "buy_supplies"))
        owner->buy_supplies(*ini_file, section);
}

void CScriptGameObject::buy_item_condition_factor(float factor)
{
    if (CInventoryOwner* owner = trading_one(*this, "buy_item_condition_factor"))
        owner->trade_terms().least_condition = factor;
}

void CScriptGameObject::buy_item_exponent(float factor)
{
    if (CInventoryOwner* owner = trading_one(*this, "buy_item_exponent"))
        set_trade_exponent(owner->trade_terms().buys_exponent, factor, "buy_item_exponent");
}

void CScriptGameObject::sell_item_exponent(float factor)
{
    if (CInventoryOwner* owner = trading_one(*this, "sell_item_exponent"))
        set_trade_exponent(owner->trade_terms().sells_exponent, factor, "sell_item_exponent");
}

void sell_condition(CScriptIniFile* ini_file, LPCSTR section) { read_trade_list(everybodys_trade().sells, ini_file, section); }
void buy_condition(CScriptIniFile* ini_file, LPCSTR section) { read_trade_list(everybodys_trade().buys, ini_file, section); }
void show_condition(CScriptIniFile* ini_file, LPCSTR section) { read_trade_list(everybodys_trade().shows, ini_file, section); }

// Everybody's shares take no part in a price: each one has those of his section or of his script. The calls stay for the
// scripts that make them.
void sell_condition(float, float) {}
void buy_condition(float, float) {}

LPCSTR CScriptGameObject::sound_prefix() const
{
    CCustomMonster* custom_monster = smart_cast<CCustomMonster*>(&object());
    if (!custom_monster)
    {
        GEnv.ScriptEngine->script_log(
            LuaMessageType::Error, "CCustomMonster : cannot access class member sound_prefix!");
        return (nullptr);
    }

    return (custom_monster->sound().sound_prefix().c_str());
}

void CScriptGameObject::sound_prefix(LPCSTR sound_prefix)
{
    CCustomMonster* custom_monster = smart_cast<CCustomMonster*>(&object());
    if (!custom_monster)
    {
        GEnv.ScriptEngine->script_log(
            LuaMessageType::Error, "CCustomMonster : cannot access class member sound_prefix!");
        return;
    }

    custom_monster->sound().sound_prefix(sound_prefix);
}

bool CScriptGameObject::is_weapon_going_to_be_strapped(CScriptGameObject const* object) const
{
    if (!object)
    {
        GEnv.ScriptEngine->script_log(LuaMessageType::Error,
            "CGameObject : cannot access class member is_weapon_going_to_be_strapped (object passed is null)!");
        return false;
    }

    CAI_Stalker const* stalker = smart_cast<CAI_Stalker const*>(&this->object());
    if (!stalker)
    {
        GEnv.ScriptEngine->script_log(
            LuaMessageType::Error, "CGameObject : cannot access class member is_weapon_going_to_be_strapped!");
        return false;
    }

    return stalker->is_weapon_going_to_be_strapped(&object->object());
}

//Alundaio: Taken from Radium
u16 CScriptGameObject::AmmoGetCount()
{
    CWeaponAmmo* ammo = smart_cast<CWeaponAmmo*>(&object());
    if (!ammo)
    {
        GEnv.ScriptEngine->script_log(
            LuaMessageType::Error, "CGameObject : cannot access class member AmmoGetCount!");
        return 0;
    }

    return ammo->m_boxCurr;
}

void CScriptGameObject::AmmoSetCount(u16 count)
{
    CWeaponAmmo* ammo = smart_cast<CWeaponAmmo*>(&object());
    if (!ammo)
    {
        GEnv.ScriptEngine->script_log(
            LuaMessageType::Error, "CGameObject : cannot access class member AmmoSetCount!");
        return;
    }

    ammo->SetRounds(count);
}

u16 CScriptGameObject::AmmoBoxSize()
{
    CWeaponAmmo* ammo = smart_cast<CWeaponAmmo*>(&object());
    if (!ammo)
    {
        GEnv.ScriptEngine->script_log(
            LuaMessageType::Error, "CGameObject : cannot access class member AmmoBoxSize!");
        return 0;
    }

    return ammo->m_boxSize;
}

float CScriptGameObject::GetArtefactHealthRestoreSpeed()
{
    CArtefact* artefact = smart_cast<CArtefact*>(&object());
    THROW(artefact);

    return artefact->GetHealthPower();
}

float CScriptGameObject::GetArtefactRadiationRestoreSpeed()
{
    CArtefact* artefact = smart_cast<CArtefact*>(&object());
    THROW(artefact);

    return artefact->GetRadiationPower();
}

float CScriptGameObject::GetArtefactSatietyRestoreSpeed()
{
    CArtefact* artefact = smart_cast<CArtefact*>(&object());
    THROW(artefact);

    return artefact->GetSatietyPower();
}

float CScriptGameObject::GetArtefactPowerRestoreSpeed()
{
    CArtefact* artefact = smart_cast<CArtefact*>(&object());
    THROW(artefact);

    return artefact->GetPowerPower();
}

float CScriptGameObject::GetArtefactBleedingRestoreSpeed()
{
    CArtefact* artefact = smart_cast<CArtefact*>(&object());
    THROW(artefact);

    return artefact->GetBleedingPower();
}

void CScriptGameObject::SetArtefactHealthRestoreSpeed(float value)
{
    CArtefact* artefact = smart_cast<CArtefact*>(&object());
    THROW(artefact);

    artefact->SetHealthPower(value);
}

void CScriptGameObject::SetArtefactRadiationRestoreSpeed(float value)
{
    CArtefact* artefact = smart_cast<CArtefact*>(&object());
    THROW(artefact);

    artefact->SetRadiationPower(value);
}

void CScriptGameObject::SetArtefactSatietyRestoreSpeed(float value)
{
    CArtefact* artefact = smart_cast<CArtefact*>(&object());
    THROW(artefact);

    artefact->SetSatietyPower(value);
}

void CScriptGameObject::SetArtefactPowerRestoreSpeed(float value)
{
    CArtefact* artefact = smart_cast<CArtefact*>(&object());
    THROW(artefact);

    artefact->SetPowerPower(value);
}

void CScriptGameObject::SetArtefactBleedingRestoreSpeed(float value)
{
    CArtefact* artefact = smart_cast<CArtefact*>(&object());
    THROW(artefact);

    artefact->SetBleedingPower(value);
}

float CScriptGameObject::GetArtefactAdditionalInventoryWeight()
{
    CArtefact* artefact = smart_cast<CArtefact*>(&object());
    THROW(artefact);

    return artefact->AdditionalInventoryWeight();
}

void CScriptGameObject::SetArtefactAdditionalInventoryWeight(float value)
{
    CArtefact* artefact = smart_cast<CArtefact*>(&object());
    THROW(artefact);

    artefact->SetAdditionalInventoryWeight(value);
}

float CScriptGameObject::GetArtefactHitImmunity(ALife::EHitType hitType)
{
    CArtefact* artefact = smart_cast<CArtefact*>(&object());
    THROW(artefact);

    return artefact->ArtefactHitImmunity(hitType);
}

void CScriptGameObject::SetArtefactHitImmunity(ALife::EHitType hitType, float value)
{
    CArtefact* artefact = smart_cast<CArtefact*>(&object());
    THROW(artefact);

    artefact->SetArtefactHitImmunity(hitType, value);
}

u32 CScriptGameObject::PlayHudMotion(pcstr M, bool mixIn, u32 state)
{
    if (CWeapon* weapon = object().cast_weapon())
    {
        if (!weapon->isHUDAnimationExist(M))
            return 0;

        return weapon->PlayHUDMotion(M, mixIn, weapon, state);
    }

    CHudItem* itm = object().cast_inventory_item()->cast_hud_item();
    if (!itm)
        return 0;

    if (!itm->isHUDAnimationExist(M))
        return 0;

    return itm->PlayHUDMotion(M, mixIn, itm, state);
}

void CScriptGameObject::SwitchState(u32 state)
{
    CWeapon* Weapon = object().cast_weapon();
    if (Weapon)
    {
        Weapon->SwitchState(state);
        return;
    }

    if (CInventoryItem* IItem = object().cast_inventory_item())
    {
        if (CHudItem* itm = IItem->cast_hud_item())
            itm->SwitchState(state);
    }
}

u32 CScriptGameObject::GetState()
{
    if (const auto weapon = object().cast_weapon())
        return weapon->GetState();

    if (CInventoryItem* IItem = object().cast_inventory_item())
    {
        if (const auto itm = IItem->cast_hud_item())
            return itm->GetState();
    }

    return 65535;
}

bool CScriptGameObject::WeaponInGrenadeMode()
{
    if (const auto wpn = smart_cast<CWeaponMagazinedWGrenade*>(&object()))
        return wpn->m_bGrenadeMode;
    return false;
}

void CScriptGameObject::MissileSetDestroyTime(u32 time)
{
    CMissile* missile = smart_cast<CMissile*>(&object());
    if (!missile)
    {
        GEnv.ScriptEngine->script_log(
            LuaMessageType::Error, "CMissile : cannot access class member MissileSetDestroyTime!");
        return;
    }

    missile->set_destroy_time(time);
}

void CScriptGameObject::ActivateHudItem()
{
    if (CInventoryItem* item = object().cast_inventory_item())
        item->ActivateItem();
}

void CScriptGameObject::DeactivateHudItem()
{
    if (CInventoryItem* item = object().cast_inventory_item())
        item->DeactivateItem();
}

void CScriptGameObject::SetBoneVisible(pcstr bone_name, bool bVisibility, bool bRecursive)
{
    IRenderVisual* visual = object().Visual();
    if (!visual)
        return;

    IKinematics* k = visual->dcast_PKinematics();
    if (!k)
        return;

    u16 bone_id = k->LL_BoneID(bone_name);
    if (bone_id == BI_NONE)
        return;

    if (bVisibility == !k->LL_GetBoneVisible(bone_id))
        k->LL_SetBoneVisible(bone_id, bVisibility, bRecursive);
}

bool CScriptGameObject::IsBoneVisible(pcstr bone_name)
{
    IRenderVisual* visual = object().Visual();
    if (!visual)
        return false;

    IKinematics* k = visual->dcast_PKinematics();
    if (!k)
        return false;

    u16 bone_id = k->LL_BoneID(bone_name);
    if (bone_id == BI_NONE)
        return false;

    return k->LL_GetBoneVisible(bone_id);
}

float CScriptGameObject::GetLuminocityHemi()
{
    CGameObject* e = &object();
    if (!e || !e->renderable_ROS())
        return 0;
    return e->renderable_ROS()->get_luminocity_hemi();
}

float CScriptGameObject::GetLuminocity()
{
    CGameObject* e = &object();
    if (!e || !e->renderable_ROS())
        return 0;
    return e->renderable_ROS()->get_luminocity();
}

void CScriptGameObject::ForceSetPosition(Fvector pos, bool bActivate)
{
    CPhysicsShellHolder* sh = object().cast_physics_shell_holder();
    if (!sh)
        return;

    if (CPhysicsShell* shell = sh->PPhysicsShell())
    {
        if (bActivate)
            sh->activate_physic_shell();

        Fmatrix M = object().XFORM();
        M.c = pos;
        M.set(M);

        shell->SetGlTransformDynamic(M);
        if (sh->character_physics_support())
            sh->character_physics_support()->ForceTransform(M);
    }
    else
    {
        GEnv.ScriptEngine->script_log(LuaMessageType::Error,
            "force_set_position: object %s has no physics shell!", object().cName().c_str());
    }
}

void CScriptGameObject::SetRemainingUses(u8 value)
{
    CInventoryItem* IItm = object().cast_inventory_item();
    if (!IItm)
        return;

    CEatableItem* eItm = IItm->cast_eatable_item();
    if (!eItm)
        return;

    eItm->SetRemainingUses(value);
}

u8 CScriptGameObject::GetRemainingUses()
{
    CInventoryItem* IItm = object().cast_inventory_item();
    if (!IItm)
        return 0;

    CEatableItem* eItm = IItm->cast_eatable_item();
    if (!eItm)
        return 0;

    return eItm->GetRemainingUses();
}

u8 CScriptGameObject::GetMaxUses()
{
    CInventoryItem* IItm = object().cast_inventory_item();
    if (!IItm)
        return 0;

    CEatableItem* eItm = IItm->cast_eatable_item();
    if (!eItm)
        return 0;

    return eItm->GetMaxUses();
}

void CScriptGameObject::IterateFeelTouch(luabind::functor<void> functor)
{
    const Feel::Touched* touched = nullptr;
    if (const TriggerVolume* volume = object().cast_trigger_volume())
        touched = &volume->visitors();
    else if (const Feel::Touch* touch = smart_cast<Feel::Touch*>(&object()))
        touched = &touch->feel_touch;
    if (!touched)
        return;
    for (const IGameObject* game_object : *touched)
        functor(game_object->ID());
}

void CScriptGameObject::SetSpatialType(u32 sptype)
{
    object().spatial.type = sptype;
    if (object().spatial_registered())
        LevelTriggers::moved(object(), object().spatial.sphere);
}

u32 CScriptGameObject::GetSpatialType()
{
    return object().spatial.type;
}

u8 CScriptGameObject::GetRestrictionType()
{
    if (const auto restr = smart_cast<CSpaceRestrictor*>(&object()))
        return restr->m_space_restrictor_type;

    return -1;
}

void CScriptGameObject::SetRestrictionType(u8 type)
{
    if (const auto restr = smart_cast<CSpaceRestrictor*>(&object()))
    {
        restr->m_space_restrictor_type = type;
        if (type != RestrictionSpace::eRestrictorTypeNone)
            Level().space_restriction_manager().register_restrictor(restr, RestrictionSpace::ERestrictorTypes(type));
        else
            Level().space_restriction_manager().unregister_restrictor(restr);
    }
}

Fmatrix* CScriptGameObject::GetTransform() const { return &object().XFORM(); }

Fmatrix* CScriptGameObject::GetBoneTransform(LPCSTR bone_name) const
{
    IKinematics* kinematics = smart_cast<IKinematics*>(object().Visual());
    if (!kinematics)
        return nullptr;

    const u16 bone_id = kinematics->LL_BoneID(bone_name);
    if (bone_id == BI_NONE)
        return nullptr;

    return &kinematics->LL_GetTransform(bone_id);
}
//-Alundaio
