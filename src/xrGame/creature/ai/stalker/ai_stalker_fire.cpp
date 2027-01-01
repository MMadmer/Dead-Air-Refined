////////////////////////////////////////////////////////////////////////////
//	Module 		: ai_stalker_fire.cpp
//	Created 	: 25.02.2003
//  Modified 	: 25.02.2003
//	Author		: Dmitriy Iassenev
//	Description : Fire and enemy parameters for monster "Stalker"
////////////////////////////////////////////////////////////////////////////

#include "pch_script.h"
#include "creature/ai/stalker/ai_stalker.h"
#include "creature/ai/stalker/ai_stalker_impl.h"
#include "item/Inventory.h"
#include "alife/ef_storage.h"
#include "base/stalker_decision_space.h"
#include "object/script_game_object.h"
#include "object/space_restrictor.h"
#include "Include/xrRender/KinematicsAnimated.h"
#include "creature/agent_manager.h"
#include "creature/before_hit.h"
#include "creature/blow_feel.h"
#include "creature/stalker_animation_manager.h"
#include "creature/stalker_planner.h"
#include "alife/ef_pattern.h"
#include "creature/memory_manager.h"
#include "creature/hit_memory_manager.h"
#include "creature/enemy_manager.h"
#include "item/item_manager.h"
#include "creature/stalker_movement_manager_smart_cover.h"
#include "creature/sight_manager.h"
#include "creature/sound_player.h"
#include "creature/cover_point.h"
#include "creature/agent_member_manager.h"
#include "creature/agent_location_manager.h"
#include "creature/danger_cover_location.h"
#include "creature/object_handler_planner.h"
#include "base/object_handler_space.h"
#include "object/visual_memory_manager.h"
#include "item/Weapon.h"
#include "base/ai/stalker/ai_stalker_space.h"
#include "player/EffectorShot.h"
#include "object/BoneProtections.h"
#include "object/script_hit.h"
#include "xrScriptEngine/script_callback_ex.h"
#include "xrScriptEngine/script_function.hpp"
#include "level/restricted_object.h"
#include "xrAICore/Navigation/ai_object_location.h"
#include "item/Missile.h"
#include "xrPhysics/IPHWorld.h"
#include "creature/stalker_animation_names.h"
#include "creature/agent_corpse_manager.h"
#include "object/CharacterPhysicsSupport.h"
#include "object/GameObject.h"
#include "level/trajectories.h"
#include "level/da_ai.h"
#include "creature/da_ai_ids.h"
#include "creature/da_ai_knowledge.h"
#include "creature/da_ai_tactics.h"
#include "creature/da_ai_senses.h" // [ai:sense] hook
#include "creature/ai/perception/transparency.h"
#include "creature/action_planner.h"
#include "creature/action_planner_action_script.h"
#include "base/ai_monster_space.h"
#include "base/ai_space.h"
#include "base/combat/Damage.h"
#include "base/combat/WeaponMount.h"
#include "creature/CustomMonster.h"
#include "creature/danger_location.h"
#include "object/Entity.h"
#include "object/entity_alive.h"
#include "object/game_cl_base.h"
#include "base/Hit.h"
#include "item/HudItem.h"
#include "item/inventory_item.h"
#include "item/InventoryOwner.h"
#include "item/item_list.h"
#include "object/Level.h"
#include "creature/member_order.h"
#include "base/section_defs.h"
#include "creature/movement_manager.h"
#include "creature/object_handler.h"
#include "base/object_manager.h"
#include "object/PHMovementControl.h"
#include "base/property_storage.h"
#include "object/seats/SeatOccupant.h"
#include "creature/stalker_animation_pair.h"
#include "creature/stalker_animation_script.h"
#include "creature/stalker_movement_manager_base.h"
#include "xrCDB/xr_area.h"
#include "xrCDB/xr_collide_defs.h"
#include "xrEngine/Feel_Touch.h"
#include "xrEngine/IGame_Level.h"
#include "xrEngine/ObjectRef.h"
#include "xrMaterialSystem/GameMtlLib.h"
#include "xrCore/Tuning.h"

using namespace StalkerSpace;

namespace
{
// configs\engine\stalker_fire.ltx
struct FireData
{
    float spread; // radians
    float shaken_spread, line_ahead, line_up;
    int rounds_to_detour;
    float mate_margin; // radians
    float looks_ahead, looks_past_enemy;

    void Read(const Tuning::Section& in)
    {
        in(spread, "spread");
        in(shaken_spread, "shaken_spread");
        in(line_ahead, "line_ahead");
        in(line_up, "line_up");
        in(rounds_to_detour, "rounds_to_detour", 1);
        in(mate_margin, "mate_margin");
        in(looks_ahead, "looks_ahead", EPS);
        in(looks_past_enemy, "looks_past_enemy");
        spread = deg2rad(spread);
        mate_margin = deg2rad(mate_margin);
    }
};
const Tuning::Table<FireData> g_fire{"engine_stalker_fire"};

struct FireSenseData
{
    float short_by, floor_apart, way_from;
    u32 enemy_seen_within;

    void Read(const Tuning::Section& in)
    {
        in(short_by, "short_by");
        in(floor_apart, "floor_apart");
        in(way_from, "way_from");
        in(enemy_seen_within, "enemy_seen_within");
    }
};
const Tuning::Table<FireSenseData> g_fire_sense{"engine_stalker_fire_sense"};

// configs\engine\stalker_grenade.ltx
struct ThrowData
{
    std::array<float, 4> farthest_by_difficulty;
    float nearest, farthest, no_target_over, no_target_ahead;
    float dead_hand_down, dead_hand_ahead;
    Fvector2 misses_by, spread;
    u32 miss_tries;
    float target_moved, hand_height;

    void Read(const Tuning::Section& in)
    {
        in(farthest_by_difficulty, "farthest_by_difficulty");
        in(nearest, "nearest");
        in(farthest, "farthest", EPS);
        in(no_target_over, "no_target_over", 1.f);
        in(no_target_ahead, "no_target_ahead", EPS);
        in(dead_hand_down, "dead_hand_down");
        in(dead_hand_ahead, "dead_hand_ahead");
        in(misses_by, "misses_by", 0.f, type_max<float>);
        in(miss_tries, "miss_tries");
        in(target_moved, "target_moved");
        in(hand_height, "hand_height");
        in(spread, "spread", EPS, type_max<float>);
    }
};
const Tuning::Table<ThrowData> g_throw{"engine_stalker_throw"};

// configs\engine\stalker_danger.ltx
struct HitCoverData
{
    u32 lasts; // ms
    float around;

    void Read(const Tuning::Section& in)
    {
        in(lasts, "hit_cover_for");
        in(around, "hit_cover_around");
    }
};
const Tuning::Table<HitCoverData> g_hit_cover{"engine_stalker_reaction"};
} // namespace

float CAI_Stalker::GetWeaponAccuracy() const
{
    float base = g_fire->spread;

    //влияние ранга на меткость
    base *= m_fRankDisperison;

    // [ai:tactics] begin accuracy
    base *= DaAi::Tactics::accuracy_mult(*this);
    // [ai:tactics] end accuracy

    base *= 1.f + g_fire->shaken_spread * sight().arms().shaken();

    if (!movement().path_completed())
    {
        if (movement().movement_type() == eMovementTypeWalk)
        {
            if (movement().body_state() == eBodyStateStand)
                return (base * m_disp_walk_stand);
            else
                return (base * m_disp_walk_crouch);
        }
        else if (movement().movement_type() == eMovementTypeRun)
        {
            if (movement().body_state() == eBodyStateStand)
                return (base * m_disp_run_stand);
            else
                return (base * m_disp_run_crouch);
        }
    }

    if (movement().body_state() == eBodyStateStand)
    {
        if (zoom_state())
            return (base * m_disp_stand_stand);
        else
            return (base * m_disp_stand_stand_zoom);
    }
    else if (zoom_state())
        return (base * m_disp_stand_crouch);
    else
        return (base * m_disp_stand_crouch_zoom);
}

namespace
{
// Of the look, as it is without a barrel to follow.
combat::Line line_of_eyes(const CAI_Stalker& npc)
{
    const stalker_movement_manager_smart_cover& movement = npc.movement();
    if (movement.body_state() != MonsterSpace::eBodyStateStand ||
        movement.movement_type() == MonsterSpace::eMovementTypeStand)
        return {npc.eye_matrix.c, npc.eye_matrix.k};

    const SRotation& look = movement.m_head.current;
    combat::Line line;
    line.direction.setHP(-look.yaw, -look.pitch);
    npc.Center(line.position);
    line.position.mad(line.direction, g_fire->line_ahead);
    line.position.y += g_fire->line_up;
    return line;
}

bool primed(const CMissile& missile)
{
    const u32 state = missile.GetState();
    return state == CMissile::eThrowStart || state == CMissile::eReady || state == CMissile::eThrow;
}

// To the target from where the hand lets go. The place the throw was planned from is another one, and the target may have gone
// further than anybody throws since.
Fvector thrown_at(const Fvector& target, const Fvector& hand, const Fvector& forward)
{
    const float farthest = g_throw->farthest;
    Fvector way = Fvector().sub(target, hand);
    const float distance = way.magnitude();
    if (!_valid(distance) || distance < g_throw->nearest || distance > g_throw->no_target_over * farthest)
        way.mul(forward, g_throw->no_target_ahead);
    else if (distance > farthest)
        way.mul(farthest / distance);

    const float gravity = physics_world()->Gravity();
    const float time = ThrowMinVelTime(way, gravity);
    TransferenceToThrowVel(way, time, gravity);
    return way;
}
} // namespace

combat::Line CAI_Stalker::line_of_fire(const Fvector&)
{
    combat::Line line;
    CInventoryItem* const item = inventory().ActiveItem();
    if (!item)
    {
        line.position = Position();
        return line;
    }

    const bool dead = !g_Alive() || AlreadyDie();
    if (CMissile* const missile = smart_cast<CMissile*>(item))
    {
        if (dead || primed(*missile))
        {
            // It leaves the hand that throws it; out of a dead one it falls.
            m_throw_position = sight().arms().hand();
            if (dead)
                m_throw_velocity.mad(Fvector().set(0.f, -g_throw->dead_hand_down, 0.f), XFORM().k,
                    g_throw->dead_hand_ahead);
            else
                m_throw_velocity = thrown_at(m_throw_target_position, m_throw_position, XFORM().k);
            m_throw_actual = false;
        }
        else
            update_throw_params();
        line.position = m_throw_position;
        line.direction.normalize(m_throw_velocity);
        VERIFY(!fis_zero(line.direction.square_magnitude()));
        return line;
    }

    CWeapon* const weapon = smart_cast<CWeapon*>(item);
    if (weapon && (dead || sight().arms().staged()))
    {
        line = {weapon->get_LastFP(), weapon->get_LastFD()};
        // The sniper of a cover is on the target already; his clip follows him.
        if (!dead && sniper_fire_mode())
        {
            const SRotation& look = movement().m_head.target;
            line.direction =
                barrel::brought(line.direction, Fvector().setHP(-look.yaw, -look.pitch), barrel::g_hold->last_reach);
        }
        VERIFY(!fis_zero(line.direction.square_magnitude()));
        return line;
    }

    if (!sight().arms().line(line))
    {
        line = line_of_eyes(*this);
        if (weapon && sniper_fire_mode())
            line.direction.setHP(-movement().m_head.target.yaw, -movement().m_head.target.pitch);
    }
    if (weapon_shot_effector().IsActive() && !(weapon && sniper_fire_mode()))
        line.direction = weapon_shot_effector_direction(line.direction);
    VERIFY(!fis_zero(line.direction.square_magnitude()));
    return line;
}

// A round leaves only at a target in sight or as suppression, and only out of a barrel that is seen to point there. What is
// thrown leaves with the swing of the hand.
bool CAI_Stalker::may_fire()
{
    const CInventoryItem* const item = inventory().ActiveItem();
    if (!item)
        return false;
    if (smart_cast<const CMissile*>(item))
        return sight().arms().lets_go();
    return da_ai_may_fire(*this) && (!g_Alive() || sight().arms().ready());
}

void CAI_Stalker::g_WeaponBones(int& L, int& R1, int& R2)
{
    int r_hand, r_finger2, l_finger1;
    CObjectHandler::weapon_bones(r_hand, r_finger2, l_finger1);
    R1 = r_hand;
    R2 = r_finger2;
    // The left hand of one who is held has let go of the weapon.
    if (held() || (!animation().script_animations().empty() && animation().script_animations().front().hand_usage()))
        L = R2;
    else
        L = l_finger1;
}

namespace
{
// The global that mods had before there were events.
bool global_lets_take(const CAI_Stalker& person, SHit& hit)
{
    CScriptHit shown(hit, CGameObject::lua_game_object(hit.who));
    static CScriptFunction<bool> before_hit("_G.CAI_Stalker__BeforeHitCallback");
    if (before_hit.find() && !before_hit(person.lua_game_object(), &shown, hit.boneID))
        return false;

    hit.power = shown.m_fPower;
    hit.impulse = shown.m_fImpulse;
    hit.dir = shown.m_tDirection;
    hit.hit_type = shown.type(hit.hit_type);
    hit.tag = shown.m_tag;
    return true;
}
} // namespace

void CAI_Stalker::Hit(SHit* pHDS)
{
    if (is_blade_in_him(*pHDS))
        return;
    SHit HDS = *pHDS;

    combat::Load load{HDS.damage(), HDS.armor_piercing, HDS.hit_type, HDS.boneID};
    combat::Vest vest;
    const bool meets_vest = m_boneHitProtection && HDS.hit_type == ALife::eHitTypeFireWound;
    if (meets_vest)
    {
        vest = {m_boneHitProtection->getBoneArmor(HDS.boneID), m_boneHitProtection->m_fHitFrac,
            m_boneHitProtection->m_hitFracType, GMLib.GetLibraryVersion() >= GAMEMTL_VERSION_CS, wounded()};
    }
    //хит может меняться в зависимости от ранга (новички получают больше хита, чем ветераны)
    combat::through_vest(load, m_fRankImmunity, meets_vest ? &vest : nullptr);
    HDS.power = load.power;

    // Who listens is asked before the man feels anything, the global first. Alone it keeps the place it always had, below.
    const bool asked = g_Alive() && BeforeHit::people_heard();
    if (asked && (!global_lets_take(*this, HDS) || !BeforeHit::person_takes(*this, HDS)))
        return;

    if (g_Alive())
    {
        bool already_critically_wounded = critically_wounded();

        // [ai:tactics] begin hit_danger_cover
        if (!already_critically_wounded)
        {
            const CCoverPoint* cover = agent_manager().member().member(this).cover();
            if (!invulnerable() && cover && HDS.initiator() && (HDS.initiator()->ID() != ID()) &&
                !fis_zero(HDS.damage()) && brain().affect_cover())
            {
                // H12: only the hit member knows the cover is dangerous; mates learn it from a taking_fire message.
                const auto mask = DaAi::Tactics::danger_cover_own_only(*this) ?
                    agent_manager().member().mask(this) :
                    CDangerLocation::squad_mask_type(-1);
                agent_manager().location().add(
                    xr_new<CDangerCoverLocation>(cover, Device.dwTimeGlobal, g_hit_cover->lasts, g_hit_cover->around,
                        mask));
            }
        }
        // [ai:tactics] end hit_danger_cover

        // [ai:morale] begin hit
        // [ai:morale] end hit

        const CEntityAlive* entity_alive = smart_cast<const CEntityAlive*>(HDS.initiator());
        if (entity_alive && !wounded() && !held())
        {
            if (is_relation_enemy(entity_alive))
                sound().play(eStalkerSoundInjuring);
        }

        if (!wounded() && !already_critically_wounded && update_critical_wounded(HDS.boneID, HDS.power))
        {
            CAI_Stalker* stalker = smart_cast<CAI_Stalker*>(HDS.who);
            if (stalker && stalker->g_Alive())
                stalker->on_critical_wound_initiator(this);
        }
    }

    if (g_Alive() && (!m_hit_callback || m_hit_callback(&HDS)))
    {
        if (!asked && !global_lets_take(*this, HDS))
            return;

        const float damageFactor = invulnerable() ? 0.f : 100.f;
        // [ai:sense] begin hit
        DaAi::Sense::on_hit(*this, HDS);
        // [ai:sense] end hit
        memory().hit().add(damageFactor * HDS.damage(), HDS.direction(), HDS.who, HDS.boneID);
        da_ai_on_hit(*this, HDS);
    }

    inherited::Hit(&HDS);
    if (g_Alive() && !wounded() && !sitting())
        feel_blow(HDS);
}

void CAI_Stalker::feel_blow(const SHit& hit)
{
    if (hit.phys_impulse() <= 0.f)
        return;

    BlowRules::Part struck = BlowRules::Part::body;
    if (const auto part = m_bones_body_parts.find(hit.bone()); part != m_bones_body_parts.end())
    {
        switch (part->second)
        {
        case critical_wound_type_head: struck = BlowRules::Part::head; break;
        case critical_wound_type_hand_left:
        case critical_wound_type_hand_right: struck = BlowRules::Part::arm; break;
        case critical_wound_type_leg_left:
        case critical_wound_type_leg_right: struck = BlowRules::Part::leg; break;
        default: break;
        }
    }
    const BlowRules::Felt felt = def_of<BlowRules>("ai_blow").felt(struck, hit.phys_impulse(), hit.damage());
    sight().struck(felt.aim);
    movement().lose_speed(felt.step);
}

void CAI_Stalker::HitSignal(float amount, Fvector& vLocalDir, IGameObject* who, s16 element) {}
void CAI_Stalker::OnItemTake(CInventoryItem* inventory_item)
{
    CObjectHandler::OnItemTake(inventory_item);
    m_item_actuality = false;
    m_best_item_frame = u32(-1);
}

void CAI_Stalker::OnItemDrop(CInventoryItem* inventory_item, bool just_before_destroy)
{
    CObjectHandler::OnItemDrop(inventory_item, just_before_destroy);

    m_item_actuality = false;
    m_best_item_frame = u32(-1);

    if (!g_Alive())
        return;

    if (!critically_wounded())
        return;

    if (inventory().ActiveItem() && (inventory().ActiveItem() != inventory_item))
        return;

    brain().CStalkerPlanner::m_storage.set_property(StalkerDecisionSpace::eWorldPropertyCriticallyWounded, false);
}

void CAI_Stalker::update_best_item_info()
{
    if (m_bTrading || !m_can_select_weapon)
        return;

    if (m_best_item_frame == Device.dwFrame)
        return;
    m_best_item_frame = Device.dwFrame;

    update_best_item_info_impl();
}

void CAI_Stalker::update_best_item_info_impl()
{
    static CScriptFunction<CScriptGameObject*> funct("ai_stalker.update_best_weapon");
    if (funct.find())
    {
        CGameObject* cur_itm = smart_cast<CGameObject*>(m_best_item_to_kill.get());
        CScriptGameObject* GO = funct(lua_game_object(), cur_itm ? cur_itm->lua_game_object() : nullptr);
        CInventoryItem* bw = GO ? smart_cast<CInventoryItem*>(&GO->object()) : nullptr;
        if (bw)
        {
            m_item_actuality = true;
            m_best_item_to_kill = {bw, &bw->object()};
            m_best_ammo = m_best_item_to_kill;
            m_best_item_value = flt_max;
            return;
        }
    }

    ai().ef_storage().alife_evaluation(false);
    if (m_item_actuality && m_best_item_to_kill && m_best_item_to_kill->can_kill())
    {
        const CEntityAlive* enemy = memory().enemy().selected();
        if (!enemy)
            return;

        ai().ef_storage().non_alife().member() = this;
        ai().ef_storage().non_alife().enemy() = enemy;
        ai().ef_storage().non_alife().member_item() = &m_best_item_to_kill->object();
        const float value = ai().ef_storage().m_pfWeaponEffectiveness->ffGetValue();
        if (fsimilar(value, m_best_item_value))
            return;
    }

    // initialize parameters
    m_item_actuality = true;
    ai().ef_storage().non_alife().member() = this;
    ai().ef_storage().non_alife().enemy() = memory().enemy().selected() ? memory().enemy().selected() : this;
    m_best_item_to_kill = nullptr;
    m_best_ammo = nullptr;
    m_best_found_item_to_kill = nullptr;
    m_best_found_ammo = nullptr;
    m_best_item_value = 0.f;

    // try to find the best item which can kill
    {
        auto I = inventory().m_all.begin();
        auto E = inventory().m_all.end();
        for (; I != E; ++I)
        {
            if ((*I)->can_kill())
            {
                ai().ef_storage().non_alife().member_item() = &(*I)->object();
                float value;
                if (memory().enemy().selected())
                    value = ai().ef_storage().m_pfWeaponEffectiveness->ffGetValue();
                else
                    value = (float)(*I)->Cost();

                if (!fsimilar(value, m_best_item_value) && (value < m_best_item_value))
                    continue;

                if (!fsimilar(value, m_best_item_value) && (value > m_best_item_value))
                {
                    m_best_item_value = value;
                    m_best_item_to_kill = {*I, &(*I)->object()};
                    continue;
                }

                VERIFY(fsimilar(value, m_best_item_value));
                if (m_best_item_to_kill && ((*I)->Cost() <= m_best_item_to_kill->Cost()))
                    continue;

                m_best_item_value = value;
                m_best_item_to_kill = {*I, &(*I)->object()};
            }
        }
    }

    // check if we found
    if (m_best_item_to_kill)
    {
        m_best_ammo = m_best_item_to_kill;
        return;
    }

    // so we do not have such an item
    // check if we remember we saw item which can kill
    // or items which can make my item killing
    {
        for (const CGameObject* object : memory().item().objects())
        {
            const CInventoryItem* inventory_item = smart_cast<const CInventoryItem*>(object);
            if (!inventory_item || !memory().item().useful(&inventory_item->object()))
                continue;
            CInventoryItem* item = inventory_item->can_kill(&inventory());
            if (item)
            {
                ai().ef_storage().non_alife().member_item() = &inventory_item->object();
                float value = ai().ef_storage().m_pfWeaponEffectiveness->ffGetValue();
                if (value > m_best_item_value)
                {
                    m_best_item_value = value;
                    m_best_found_item_to_kill = {inventory_item, object};
                    m_best_found_ammo = nullptr;
                    m_best_ammo = {item, &item->object()};
                }
            }
            else
            {
                item = inventory_item->can_make_killing(&inventory());
                if (!item)
                    continue;

                ai().ef_storage().non_alife().member_item() = &item->object();
                float value = ai().ef_storage().m_pfWeaponEffectiveness->ffGetValue();
                if (value > m_best_item_value)
                {
                    m_best_item_value = value;
                    m_best_item_to_kill = {item, &item->object()};
                    m_best_found_item_to_kill = nullptr;
                    m_best_found_ammo = {inventory_item, object};
                }
            }
        }
    }

    // check if we found such an item
    if (m_best_found_item_to_kill || m_best_found_ammo)
        return;

    // check if we remember we saw item to kill
    // and item which can make this item killing
    for (const CGameObject* object : memory().item().objects())
    {
        const CInventoryItem* inventory_item = smart_cast<const CInventoryItem*>(object);
        if (!inventory_item || !memory().item().useful(&inventory_item->object()))
            continue;
        const CInventoryItem* item = inventory_item->can_kill(memory().item().objects());
        if (item)
        {
            ai().ef_storage().non_alife().member_item() = &inventory_item->object();
            float value = ai().ef_storage().m_pfWeaponEffectiveness->ffGetValue();
            if (value > m_best_item_value)
            {
                m_best_item_value = value;
                m_best_found_item_to_kill = {inventory_item, object};
                m_best_found_ammo = {item, &item->object()};
            }
        }
    }
}

bool CAI_Stalker::item_to_kill()
{
    update_best_item_info();
    return (!!m_best_item_to_kill);
}

bool CAI_Stalker::item_can_kill()
{
    update_best_item_info();
    return (!!m_best_ammo);
}

bool CAI_Stalker::remember_item_to_kill()
{
    update_best_item_info();
    return (!!m_best_found_item_to_kill);
}

bool CAI_Stalker::remember_ammo()
{
    update_best_item_info();
    return (!!m_best_found_ammo);
}

bool CAI_Stalker::ready_to_kill()
{
    return (m_best_item_to_kill && inventory().ActiveItem() &&
        (inventory().ActiveItem()->object().ID() == m_best_item_to_kill->object().ID()) &&
        m_best_item_to_kill->ready_to_kill());
}

bool CAI_Stalker::ready_to_detour()
{
    if (!ready_to_kill())
        return (false);

    CWeapon* weapon = smart_cast<CWeapon*>(m_best_item_to_kill.get());
    if (!weapon)
        return (false);

    return (weapon->GetAmmoElapsed() > weapon->GetAmmoMagSize() / g_fire->rounds_to_detour);
}

namespace detail::stalker::fire
{
class ray_query_param
{
public:
    CAI_Stalker* m_holder;
    float m_power;
    float m_power_threshold;
    bool m_can_kill_enemy;
    bool m_can_kill_member;
    float m_pick_distance;

public:
    IC ray_query_param(const CAI_Stalker* holder, float power_threshold, float distance)
    {
        m_holder = const_cast<CAI_Stalker*>(holder);
        m_power_threshold = power_threshold;
        m_power = 1.f;
        m_can_kill_enemy = false;
        m_can_kill_member = false;
        m_pick_distance = distance;
    }
};

IC bool ray_query_callback(collide::rq_result& result, void* params)
{
    ray_query_param* param = (ray_query_param*)params;
    float power = Perception::transparency(result.O, result.element);
    param->m_power *= power;

    if (!result.O)
    {
        if (param->m_power > param->m_power_threshold)
            return (true);

        param->m_pick_distance = result.range;
        return (false);
    }

    CEntityAlive* entity_alive = smart_cast<CEntityAlive*>(result.O);
    if (!entity_alive)
    {
        if (param->m_power > param->m_power_threshold)
            return (true);

        param->m_pick_distance = result.range;
        return (false);
    }

    if (param->m_holder->is_relation_enemy(entity_alive))
        param->m_can_kill_enemy = true;
    else
        param->m_can_kill_member = true;

    param->m_pick_distance = result.range;
    return (false);
}
} // namespace detail::stalker::fire

void CAI_Stalker::can_kill_entity(
    const Fvector& position, const Fvector& direction, float distance, collide::rq_results& rq_storage)
{
    using namespace ::detail::stalker::fire;

    VERIFY(!fis_zero(direction.square_magnitude()));

    // [ai:sense] begin can_kill_entity
    // Unculled like the bullet itself: a back face the bullet will hit is not a free line of fire.
    collide::ray_defs ray_defs(position, direction, distance, DaAi::Sense::bullet_ray, collide::rqtBoth);
    // [ai:sense] end can_kill_entity
    VERIFY(!fis_zero(ray_defs.dir.square_magnitude()));

    ray_query_param params(this, memory().visual().transparency_threshold(), distance);

    Level().ObjectSpace.RayQuery(rq_storage, ray_defs, ray_query_callback, &params, nullptr, this);
    m_can_kill_enemy = m_can_kill_enemy || params.m_can_kill_enemy;
    m_can_kill_member = m_can_kill_member || params.m_can_kill_member;
    m_pick_distance = _max(m_pick_distance, params.m_pick_distance);
}

void CAI_Stalker::can_kill_entity_from(const Fvector& position, Fvector direction, float distance)
{
    m_pick_distance = 0.f;
    rq_storage.r_clear();
    can_kill_entity(position, direction, distance, rq_storage);
    if (m_can_kill_member && m_can_kill_enemy)
        return;

    float yaw, pitch, safety_fire_angle = g_fire->mate_margin;
    direction.getHP(yaw, pitch);

    direction.setHP(yaw, pitch - safety_fire_angle);
    can_kill_entity(position, direction, distance, rq_storage);
    if (m_can_kill_member && m_can_kill_enemy)
        return;

    direction.setHP(yaw, pitch + safety_fire_angle);
    can_kill_entity(position, direction, distance, rq_storage);
    if (m_can_kill_member)
        return;

    bool can_kill_enemy = m_can_kill_enemy;

    direction.setHP(yaw - safety_fire_angle, pitch);
    can_kill_entity(position, direction, distance, rq_storage);
    m_can_kill_enemy = can_kill_enemy;
    if (m_can_kill_member)
        return;

    direction.setHP(yaw + safety_fire_angle, pitch);
    can_kill_entity(position, direction, distance, rq_storage);
    m_can_kill_enemy = can_kill_enemy;
}

IC float CAI_Stalker::start_pick_distance() const
{
    float result = g_fire->looks_ahead;
    if (!memory().enemy().selected())
        return (result);

    // The ray reaches past the enemy as the NPC knows him (W3): exact while seen, the belief otherwise.
    return (_max(result, DaAi::Know::known_distance(*this, *memory().enemy().selected()) + g_fire->looks_past_enemy));
}

float CAI_Stalker::pick_distance()
{
    if (!inventory().ActiveItem())
        return (start_pick_distance());

    update_can_kill_info();
    return (m_pick_distance);
}

void CAI_Stalker::update_can_kill_info()
{
    if (m_pick_frame_id == Device.dwFrame)
        return;

    m_pick_frame_id = Device.dwFrame;
    m_can_kill_member = false;
    m_can_kill_enemy = false;

    VERIFY(inventory().ActiveItem());
    const combat::Line line = line_of_fire();
    can_kill_entity_from(line.position, line.direction, start_pick_distance());
}

bool CAI_Stalker::undetected_anomaly()
{
    return inside_anomaly();
}

bool CAI_Stalker::inside_anomaly()
{
    for (IGameObject* object : feel_touch)
    {
        const CSpaceRestrictor* const zone = anomaly_of(object);
        if (zone && zone->HarmsCreatures())
            return (true);
    }

    return (false);
}

bool CAI_Stalker::zoom_state() const
{
    if (!inventory().ActiveItem())
        return (false);

    if ((movement().movement_type() != eMovementTypeStand) && (movement().body_state() != eBodyStateCrouch) &&
        !movement().path_completed())
        return (false);

    switch (CObjectHandler::planner().current_action_state_id())
    {
    case ObjectHandlerSpace::eWorldOperatorAim1:
    case ObjectHandlerSpace::eWorldOperatorAim2:
    case ObjectHandlerSpace::eWorldOperatorAimingReady1:
    case ObjectHandlerSpace::eWorldOperatorAimingReady2:
    case ObjectHandlerSpace::eWorldOperatorQueueWait1:
    case ObjectHandlerSpace::eWorldOperatorQueueWait2:
    case ObjectHandlerSpace::eWorldOperatorFire1:
    // we need this 2 operators to prevent fov/range switching
    case ObjectHandlerSpace::eWorldOperatorReload1:
    case ObjectHandlerSpace::eWorldOperatorReload2:
    case ObjectHandlerSpace::eWorldOperatorForceReload1:
    case ObjectHandlerSpace::eWorldOperatorForceReload2: return (true);
    }

    return (false);
}

void CAI_Stalker::update_range_fov(float& new_range, float& new_fov, float start_range, float start_fov)
{
    float range = start_range, fov = start_fov;

    if (zoom_state())
        inventory().ActiveItem()->modify_holder_params(range, fov);

    VERIFY2(start_fov < 180.f, make_string("[%s] %f", cName().c_str(), start_fov));
    VERIFY2(fov < 180.f, make_string("fix addon multiplier for weapon or scope %s (fov=%f)",
                             inventory().ActiveItem()->object().cName().c_str(), fov));

    return (inherited::update_range_fov(new_range, new_fov, range, fov));
}

bool CAI_Stalker::fire_make_sense()
{
    // [ai:tactics] begin fire_make_sense
    if (bool result{}; DaAi::Tactics::hook_fire_make_sense(*this, result))
        return result;
    // [ai:tactics] end fire_make_sense

    // if we do not have an enemy
    const CEntityAlive* enemy = memory().enemy().selected();
    if (!enemy)
        return (false);

    if ((pick_distance() + g_fire_sense->short_by) < Position().distance_to(enemy->Position()))
        return (false);

    if (_abs(Position().y - enemy->Position().y) > g_fire_sense->floor_apart)
        return (false);

    if (pick_distance() < g_fire_sense->way_from)
        return (false);

    if (memory().visual().visible_right_now(enemy))
        return (true);

    u32 last_time_seen = memory().visual().visible_object_time_last_seen(enemy);
    if (last_time_seen == u32(-1))
        return (false);

    if (Device.dwTimeGlobal > last_time_seen + g_fire_sense->enemy_seen_within)
        return (false);

    // if we do not have a weapon
    if (!best_weapon())
        return (false);

    // if we do not have automatic weapon
    const int weapon_type = best_weapon()->object().ef_weapon_type();
    switch (StalkerSpace::convert_weapon_type(weapon_type))
    {
    case WeaponTypes::SubmashineGun:
    case WeaponTypes::MashineGun:
        break;
    default:
        return (false);
    }

    return (true);
}

// shot effector stuff
void CAI_Stalker::on_weapon_shot_start(CWeapon* weapon)
{
    weapon_shot_effector().SetRndSeed(m_weapon_shot_random_seed);
    weapon_shot_effector().Shot(weapon);
}

void CAI_Stalker::on_weapon_shot_update() {}
void CAI_Stalker::on_weapon_shot_stop() {}
void CAI_Stalker::on_weapon_shot_remove(CWeapon* weapon) {}
void CAI_Stalker::on_weapon_hide(CWeapon* weapon) {}
void CAI_Stalker::notify_on_wounded_or_killed(IGameObject* object)
{
    CAI_Stalker* stalker = smart_cast<CAI_Stalker*>(object);
    if (!stalker)
        return;

    if (!stalker->g_Alive())
        return;

    stalker->on_enemy_wounded_or_killed(this);

    using MEMBER_CORPSES = CAgentCorpseManager::MEMBER_CORPSES;

    const MEMBER_CORPSES& corpses = agent_manager().corpse().corpses();
    if (std::find(corpses.begin(), corpses.end(), this) != corpses.end())
        return;

    agent_manager().corpse().register_corpse(this);
}

void CAI_Stalker::notify_on_wounded_or_killed()
{
    const IGameObject* object = memory().hit().last_hit_object();
    if (!object)
        return;

    notify_on_wounded_or_killed(const_cast<IGameObject*>(object));
}

void CAI_Stalker::wounded(bool value)
{
    if (m_wounded == value)
        return;

    if (!g_Alive())
        return;

    if (value)
    {
        notify_on_wounded_or_killed();
        // A wounded man lies on the ground.
        sitting().leave(SeatManner::Forced);
    }

    m_wounded = value;

    if (!m_wounded && g_Alive())
        character_physics_support()->CreateCharacterSafe();

    if (!m_wounded)
        return;

    character_physics_support()->movement()->DestroyCharacter();

    if (!agent_manager().member().registered_in_combat(this))
        return;

    agent_manager().member().unregister_in_combat(this);
}

bool CAI_Stalker::wounded(const CRestrictedObject* object) const
{
    if (!wounded())
        return (false);

    VERIFY(object);
    if (!object->accessible(Position()))
        return (false);

    if (!object->accessible(ai_location().level_vertex_id()))
        return (false);

    return (true);
}

bool CAI_Stalker::use_default_throw_force() { return (false); }
bool CAI_Stalker::use_throw_randomness() { return (false); }
float CAI_Stalker::missile_throw_force()
{
    // What leaves the hand now has its speed from the line it has just been given.
    const CMissile* const missile = smart_cast<const CMissile*>(inventory().ActiveItem());
    if (g_Alive() && !AlreadyDie() && !(missile && primed(*missile)))
        update_throw_params();
    return (m_throw_velocity.magnitude());
}

void CAI_Stalker::compute_throw_miss(u32 const vertex_id)
{
    float const throw_miss_radius = ::Random.randF(g_throw->misses_by.x, g_throw->misses_by.y);

    CLevelGraph const& level_graph = ai().level_graph();
    for (u32 i = 0; i < g_throw->miss_tries; ++i)
    {
        Fvector const direction = Fvector().random_dir();
        Fvector const check_position = Fvector().mad(m_throw_target_position, direction, throw_miss_radius);
        u32 const check_vertex_id =
            level_graph.check_position_in_direction(vertex_id, m_throw_target_position, check_position);
        if (!level_graph.valid_vertex_id(check_vertex_id))
            continue;

        m_throw_target_position = check_position;
        return;
    }
}

void CAI_Stalker::throw_target_impl(const Fvector& position, IGameObject* throw_ignore_object)
{
    float distance_to_sqr = position.distance_to_sqr(m_throw_target_position);
    m_throw_actual = m_throw_actual && (distance_to_sqr < _sqr(g_throw->target_moved));
    m_throw_target_position = position;
    m_throw_ignore_object = throw_ignore_object;
}

void CAI_Stalker::throw_target(const Fvector& position, IGameObject* throw_ignore_object)
{
    throw_target_impl(position, throw_ignore_object);
}

void CAI_Stalker::throw_target(const Fvector& position, u32 const vertex_id, IGameObject* throw_ignore_object)
{
    throw_target_impl(position, throw_ignore_object);
    compute_throw_miss(vertex_id);
}

void CAI_Stalker::check_throw_trajectory(const float& throw_time)
{
    m_throw_enabled = false;

    xr_vector<trajectory_pick>* trajectory_picks = nullptr;
    xr_vector<Fvector>* collide_tris = nullptr;

    Fvector box_size = {0.f, 0.f, 0.f};

    if (!trajectory_intersects_geometry(throw_time, m_throw_position, m_throw_target_position, m_throw_velocity,
            m_throw_collide_position, this, m_throw_ignore_object, rq_storage, trajectory_picks, collide_tris,
            box_size))
    {
        m_throw_collide_position = Fvector().set(flt_max, flt_max, flt_max);
        m_throw_enabled = true;
    }
}

void CAI_Stalker::update_throw_params()
{
    if (m_throw_actual)
    {
        if (m_computed_object_position.similar(Position()))
        {
            if (m_computed_object_direction.similar(Direction()))
            {
                VERIFY(_valid(m_throw_velocity));
                return;
            }
        }
    }

    m_throw_actual = true;
    m_computed_object_position = Position();
    m_computed_object_direction = Direction();

    m_throw_position = Position();

    CMissile* const pMissile = smart_cast<CMissile*>(inventory().ActiveItem());
    if (pMissile)
    {
        static const LPCSTR third_person_offset_id = "third_person_throw_point_offset";

        if (!pSettings->line_exist(pMissile->cNameSect(), third_person_offset_id))
        {
            m_throw_position.y += g_throw->hand_height;

            if (pMissile)
            {
                Fvector offset;
                XFORM().transform_dir(offset, pMissile->throw_point_offset());
                m_throw_position.add(offset);
            }
        }
        else
            m_throw_position.add(pSettings->r_fvector3(pMissile->cNameSect(), third_person_offset_id));
    }

    const auto& distances = g_throw->farthest_by_difficulty;
    float const max_distance = distances[std::min(size_t(u32(g_SingleGameDifficulty)), distances.size() - 1)];

    // computing velocity with minimum magnitude
    m_throw_velocity.sub(m_throw_target_position, m_throw_position);

    if (m_throw_velocity.magnitude() > max_distance)
    {
        m_throw_enabled = false;

        return;
    }

    float time = ThrowMinVelTime(m_throw_velocity, physics_world()->Gravity());
    TransferenceToThrowVel(m_throw_velocity, time, physics_world()->Gravity());

    check_throw_trajectory(time);

    m_throw_velocity.mul(::Random.randF(g_throw->spread.x, g_throw->spread.y));
}

void CAI_Stalker::on_throw_completed()
{
    agent_manager().member().on_throw_completed();
    m_last_throw_time = Device.dwTimeGlobal;
}

bool CAI_Stalker::critically_wounded()
{
    if (critical_wound_type() == critical_wound_type_dummy)
        return (false);

    if (!brain().CStalkerPlanner::m_storage.property(StalkerDecisionSpace::eWorldPropertyCriticallyWounded))
    {
        critical_wounded_state_stop();
        return (false);
    }

    return (true);
}

bool CAI_Stalker::critical_wound_external_conditions_suitable()
{
    if (movement().body_state() != eBodyStateStand)
        return (false);

    if (animation().non_script_need_update())
        return (false);

    CWeapon* active_weapon = smart_cast<CWeapon*>(inventory().ActiveItem());
    if (!active_weapon)
        return (false);

    if (movement().in_smart_cover())
        return (false);

    switch (active_weapon->animation_slot())
    {
    case 1: // pistols
    case 2: // automatic weapon
    case 3: // rifles
        break;
    default: return (false);
    }

    if (!agent_manager().member().registered_in_combat(this))
        return (false);

    //	Msg								("%6d executing critical hit",Device.dwTimeGlobal);
    animation().global().make_inactual();
    return (true);
}

void CAI_Stalker::remove_critical_hit()
{
    brain().CStalkerPlanner::m_storage.set_property(StalkerDecisionSpace::eWorldPropertyCriticallyWounded, false);

    animation().global().remove_callback(MakeDelegate<&CAI_Stalker::remove_critical_hit>(this));
}

void CAI_Stalker::critical_wounded_state_start()
{
    brain().CStalkerPlanner::m_storage.set_property(StalkerDecisionSpace::eWorldPropertyCriticallyWounded, true);

    animation().global().add_callback(MakeDelegate<&CAI_Stalker::remove_critical_hit>(this));
}

bool CAI_Stalker::can_cry_enemy_is_wounded() const
{
    if (!brain().initialized())
        return (false);

    if (brain().current_action_id() != StalkerDecisionSpace::eWorldOperatorCombatPlanner)
        return (false);

    if (!agent_manager().member().group_behaviour())
        return (false);

    using planner_type = CActionPlannerActionScript<CAI_Stalker>;
    planner_type* planner = smart_cast<planner_type*>(&brain().current_action());
    VERIFY(planner);

    switch (planner->current_action_id())
    {
    case StalkerDecisionSpace::eWorldOperatorGetReadyToKill:
    case StalkerDecisionSpace::eWorldOperatorGetReadyToDetour:
    case StalkerDecisionSpace::eWorldOperatorKillEnemy:
    case StalkerDecisionSpace::eWorldOperatorTakeCover:
    case StalkerDecisionSpace::eWorldOperatorLookOut:
    case StalkerDecisionSpace::eWorldOperatorHoldPosition:
    case StalkerDecisionSpace::eWorldOperatorDetourEnemy:
    case StalkerDecisionSpace::eWorldOperatorSearchEnemy:
    case StalkerDecisionSpace::eWorldOperatorKillEnemyIfNotVisible:
    case StalkerDecisionSpace::eWorldOperatorKillEnemyIfCriticallyWounded:
    case StalkerDecisionSpace::eWorldOperatorThrowGrenade:
    case StalkerDecisionSpace::eWorldOperatorGetDistance:
    case StalkerDecisionSpace::eWorldOperatorLowCover:
    case StalkerDecisionSpace::eWorldOperatorInSmartCover: return (true);
    case StalkerDecisionSpace::eWorldOperatorGetItemToKill:
    case StalkerDecisionSpace::eWorldOperatorRetreatFromEnemy:
    case StalkerDecisionSpace::eWorldOperatorPostCombatWait:
    case StalkerDecisionSpace::eWorldOperatorHideFromGrenade:
    case StalkerDecisionSpace::eWorldOperatorSuddenAttack:
    case StalkerDecisionSpace::eWorldOperatorKillEnemyIfPlayerOnThePath:
    case StalkerDecisionSpace::eWorldOperatorKillWoundedEnemy:
    case StalkerDecisionSpace::eWorldOperatorCriticallyWounded: return (false);
    // [ai:core] begin da_operators
    case DaAi::Ids::op_suppress_fire:
    case DaAi::Ids::op_fall_back:
    case DaAi::Ids::op_hold_ambush:
    case DaAi::Ids::op_return_fire:
    case DaAi::Ids::op_search_handover:
    case DaAi::Ids::op_flank:
    case DaAi::Ids::op_search_sweep:
    case DaAi::Ids::op_search_overwatch: return (false);
    // [ai:core] end da_operators
    // an operator a script gave the planner
    default: return (false);
    }
}

void CAI_Stalker::on_critical_wound_initiator(const CAI_Stalker* critically_wounded)
{
    if (!g_Alive())
        return;

    if (!can_cry_enemy_is_wounded())
        return;

    sound().play(eStalkerSoundEnemyCriticallyWounded);
}

void CAI_Stalker::on_enemy_wounded_or_killed(const CAI_Stalker* wounded_or_killed)
{
    if (!g_Alive())
        return;

    if (!can_cry_enemy_is_wounded())
        return;

    sound().play(eStalkerSoundEnemyKilledOrWounded);
}

bool CAI_Stalker::can_kill_member()
{
    if (!animation().script_animations().empty())
        return (false);

    update_can_kill_info();
    return (m_can_kill_member);
}

bool CAI_Stalker::can_kill_enemy()
{
    VERIFY(inventory().ActiveItem());
    update_can_kill_info();
    return (m_can_kill_enemy);
}

bool CAI_Stalker::too_far_to_kill_enemy(const Fvector& position)
{
    // [ai:tactics] begin too_far_to_kill_enemy
    if (bool result{}; DaAi::Tactics::hook_too_far(*this, position, result))
        return result;
    // [ai:tactics] end too_far_to_kill_enemy

    return (false);
}
