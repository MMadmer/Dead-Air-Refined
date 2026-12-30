////////////////////////////////////////////////////////////////////////////
//	Module 		: ai_stalker.h
//	Created 	: 25.02.2003
//  Modified 	: 25.02.2003
//	Author		: Dmitriy Iassenev
//	Description : AI Behaviour for monster "Stalker"
////////////////////////////////////////////////////////////////////////////

#pragma once
#include "creature/CustomMonster.h"
#include "creature/object_handler.h"
#include "item/HandsMount.h"
#include "object/dangling_parts.h"
#include "creature/AI_PhraseDialogManager.h"
#include "player/step_manager.h"
#include "xrEngine/ObjectRef.h"
#include "creature/action_base.h"
#include "creature/action_planner.h"
#include "object/ai/perception/eye.h"
#include "object/GameObject.h"
#include "creature/property_evaluator.h"
#include "creature/stalker_animation_names.h"
#include "xrCDB/xr_collide_defs.h"
#include "base/alife_space.h"
#include "base/inventory_space.h"

class CAttachmentOwner;
class CEnemyManager;
class CEntity;
class CEntityAlive;
class CInventory;
class CInventoryItem;
class CInventoryOwner;
class CItemManager;
class CMemoryManager;
class CMovementManager;
class CPHDestroyable;
class CPHSynchronize;
class CParticlesPlayer;
class CPhraseDialogManager;
class CPhysicsShellHolder;
class CSE_Abstract;
class CScriptEntity;
class CScriptEntityAction;
class CScriptGameObject;
class CSound_UserDataVisitor;
class Seat;
struct GameEvent;
struct KnifeKill;
struct SHit;
namespace MonsterSpace { struct SBoneRotation; }
namespace Perception { struct Belief; }
namespace Perception { struct Estimate; }
namespace combat { class IWeaponMount; }
namespace combat { struct Line; }

template <typename _object_type>
class CActionBase;

template <typename _object_type>
class CPropertyEvaluator;

template <typename _object_type, bool _reverse_search, typename _world_operator, typename _condition_evaluator,
    typename _world_operator_ptr, typename _condition_evaluator_ptr>
class CActionPlanner;

using script_planner = CActionPlanner<CScriptGameObject, false, CActionBase<CScriptGameObject>, CPropertyEvaluator<CScriptGameObject>, CActionBase<CScriptGameObject>*, CPropertyEvaluator<CScriptGameObject>*>;

namespace MonsterSpace
{
enum EMovementDirection : u32;
}

namespace StalkerSpace
{
enum EBodyAction : u32;
}

namespace smart_cover
{
class cover;
class loophole;

namespace transitions
{
class action;
}
}

enum ECriticalWoundType : u32;

namespace DaAi
{
struct NpcState;
}

class CALifeSimulator;
class CCharacterPhysicsSupport;
class CWeapon;
class CCoverPoint;
class CCoverEvaluatorCloseToEnemy;
class CCoverEvaluatorFarFromEnemy;
class CCoverEvaluatorBest;
class CCoverEvaluatorAngle;
class CCoverEvaluatorSafe;
class CCoverEvaluatorAmbush;
class CAgentManager;
class CMotionDef;
class CStalkerAnimationManager;
class CStalkerPlanner;
class CSightManager;
class stalker_movement_manager_smart_cover;
class CStalkerSoundDataVisitor;
class CWeaponShotEffector;
struct SBoneProtections;
class CDangerLocation;
class CRestrictedObject;

class CAI_Stalker : public CCustomMonster, public CObjectHandler, public CAI_PhraseDialogManager, public CStepManager
{
protected:
    using inherited = CCustomMonster;

public:
    void begin_talk_with(const shared_str& dialog) override { SetFirstDialog(dialog); }
    using inherited::useful;
    using inherited::evaluate;

private:
    CStalkerAnimationManager* m_animation_manager;
    CStalkerPlanner* m_brain;
    CSightManager* m_sight_manager;
    stalker_movement_manager_smart_cover* m_movement_manager;

    const script_planner* m_debug_planner;

    // ALife
private:
    SBoneProtections* m_boneHitProtection;

    // weapon dispersion
private:
    float m_disp_walk_stand;
    float m_disp_walk_crouch;
    float m_disp_run_stand;
    float m_disp_run_crouch;
    float m_disp_stand_stand;
    float m_disp_stand_crouch;
    float m_disp_stand_stand_zoom;
    float m_disp_stand_crouch_zoom;

private:

private:
    float m_fRankDisperison;
    float m_fRankVisibility;
    float m_fRankImmunity;

    // best item/ammo selection members
public:
    bool m_item_actuality;
    // once-per-frame gate for update_best_item_info: 4 GOAP evaluators plus the script
    // hook each ran a full inventory walk per update; invalidated on take/drop/enemy
    // change/reinit, so the within-frame answer is genuinely identical
    u32 m_best_item_frame{ u32(-1) };
    ObjectRef<CInventoryItem> m_best_item_to_kill;
    float m_best_item_value;
    ObjectRef<CInventoryItem> m_best_ammo;
    ObjectRef<const CInventoryItem> m_best_found_item_to_kill;
    ObjectRef<const CInventoryItem> m_best_found_ammo;

    // covers being used
public:
    CCoverEvaluatorCloseToEnemy* m_ce_close;
    CCoverEvaluatorFarFromEnemy* m_ce_far;
    CCoverEvaluatorBest* m_ce_best;
    CCoverEvaluatorAngle* m_ce_angle;
    CCoverEvaluatorSafe* m_ce_safe;
    CCoverEvaluatorAmbush* m_ce_ambush;

    // physics support
public:
    CCharacterPhysicsSupport* m_pPhysics_support;
    DanglingParts m_dangling;

public:
    bool m_wounded;

public:
    CAI_Stalker();
    virtual ~CAI_Stalker();

public:
    virtual CCharacterPhysicsSupport* character_physics_support() override { return m_pPhysics_support; }
    virtual const CCharacterPhysicsSupport* character_physics_support() const override { return m_pPhysics_support; }
    virtual CPHDestroyable* ph_destroyable() override;
    virtual CAttachmentOwner* cast_attachment_owner() override { return this; }
    virtual CInventoryOwner* cast_inventory_owner() override { return this; }
    virtual CEntityAlive* cast_entity_alive() override { return this; }
    virtual CEntity* cast_entity() override { return this; }
    virtual CGameObject* cast_game_object() override { return this; }
    virtual CPhysicsShellHolder* cast_physics_shell_holder() override { return this; }
    virtual CParticlesPlayer* cast_particles_player() override { return this; }
    virtual Feel::Sound* dcast_FeelSound() override { return this; }
    virtual CAI_Stalker* cast_stalker() override { return this; }
    virtual CCustomMonster* cast_custom_monster() override { return this; }
    virtual CScriptEntity* cast_script_entity() override { return this; }
public:
    void init();
    virtual void Load(LPCSTR section) override;
    virtual void reinit() override;
    virtual void reload(LPCSTR section) override;
    virtual void LoadSounds(LPCSTR section);

    virtual bool net_Spawn(CSE_Abstract* DC) override;
    virtual void net_Export(NET_Packet& P) override;
    virtual void net_Destroy() override;
    void OnChangeVisual() override;
    virtual void net_Save(NET_Packet& P) override;
    virtual bool net_SaveRelevant() override;

    // save/load server serialization
    virtual void save(NET_Packet& output_packet) override;
    virtual void load(IReader& input_packet) override;

    virtual void UpdateCL() override;
    virtual void shedule_Update(u32 dt) override;
    virtual void Think() override;
    virtual void SelectAnimation(const Fvector& _view, const Fvector& _move, float speed) override;
    virtual bool UsedAI_Locations() override;

    virtual void g_WeaponBones(int& L, int& R1, int& R2) override;
    combat::IWeaponMount* weapon_mount() override { return &m_hands; }
    // What is thrown leaves from where the throw was worked out for, whatever `reach` says.
    combat::Line line_of_fire(const Fvector& reach = {});
    bool may_fire();
    virtual void HitSignal(float P, Fvector& vLocalDir, IGameObject* who, s16 element) override;
    virtual void Die(IGameObject* who) override;

    virtual void OnEvent(const GameEvent& event) override;
    virtual void feel_touch_new(IGameObject* O) override;
    virtual void feel_touch_delete(IGameObject* O) override;
    void on_ownership_reject(IGameObject* O, bool just_before_destroy);
    void renderable_Parts(SceneParts& parts) override;
    virtual void Exec_Look(float dt) override;
    virtual void Hit(SHit* pHDS) override;
    void feel_blow(const SHit& hit);
    virtual void PHHit(SHit& H) override;
    Perception::Notice eye_notices(IGameObject& object) override;
    const Perception::Belief* belief(u16 id) const override;
    void learn(const CEntityAlive& creature, const Perception::Estimate& word) override;
    virtual float Radius() const override;

    virtual bool useful(const CItemManager* manager, const CGameObject* object) const override;
    virtual float evaluate(const CItemManager* manager, const CGameObject* object) const override;
    virtual bool useful(const CEnemyManager* manager, const CEntityAlive* object) const override;

    // PDA && Dialogs
    //	virtual void						ReceivePdaMessage					(u16 who, EPdaMsg msg, shared_str
    // info_id);
    virtual void UpdateAvailableDialogs(CPhraseDialogManager* partner) override;

    // scripts
    virtual CWeapon* GetCurrentWeapon() const;
    virtual u32 GetWeaponAmmo() const;
    //	virtual CInventoryItem				*GetCurrentEquipment	() const; <- moved to
    // InventoryOwner::GetCurrentOutfit
    virtual CInventoryItem* GetMedikit() const;
    virtual CInventoryItem* GetFood() const;
    virtual bool bfAssignMovement(CScriptEntityAction* tpEntityAction) override;
    virtual bool bfAssignWatch(CScriptEntityAction* tpEntityAction) override;
    virtual void ResetScriptData(void* P = 0) override;
    virtual bool bfAssignObject(CScriptEntityAction* tpEntityAction) override;
    virtual bool bfAssignAnimation(CScriptEntityAction* tpEntityAction) override;

    // physics
    virtual u16 PHGetSyncItemsNumber() override { return inherited::PHGetSyncItemsNumber(); }
    virtual CPHSynchronize* PHGetSyncItem(u16 item) override { return inherited::PHGetSyncItem(item); }
    // miscellanious functions
    void DropItemSendMessage(IGameObject* O);
    virtual ALife::ERelationType tfGetRelationType(const CEntityAlive* tpEntityAlive) const override;
    virtual const SRotation Orientation() const override;
    virtual const MonsterSpace::SBoneRotation& head_orientation() const override;

    // InventoryOwner stuff
    virtual bool CanPutInSlot(PIItem item, u32 slot) override { return (slot != OUTFIT_SLOT) && (slot != PDA_SLOT); };
    //////////////////////////////////////////////////////////////////////////
    // action/evaluators support functions
    //////////////////////////////////////////////////////////////////////////
public:
    virtual void OnItemTake(CInventoryItem* inventory_item) override;
    virtual void OnItemDrop(CInventoryItem* inventory_item, bool just_before_destroy) override;
    bool item_to_kill();
    bool item_can_kill();
    bool remember_item_to_kill();
    bool remember_ammo();
    bool ready_to_kill();
    bool ready_to_detour();
    void update_best_item_info();
    void update_best_item_info_impl();
    void ResetBoneProtections(pcstr imm_sect, pcstr bone_sect);
    virtual float GetWeaponAccuracy() const override;
    virtual bool unlimited_ammo() override;
    virtual void spawn_supplies() override;
    IC CAgentManager& agent_manager() const;

    virtual bool human_being() const override { return (true); }
    bool undetected_anomaly();
    bool inside_anomaly();

private:
    bool m_can_kill_member;
    bool m_can_kill_enemy;
    float m_pick_distance;
    u32 m_pick_frame_id;
    collide::rq_results rq_storage;

private:
    void can_kill_entity(
        const Fvector& position, const Fvector& direction, float distance, collide::rq_results& rq_storage);
    void can_kill_entity_from(const Fvector& position, Fvector direction, float distance);
    void update_can_kill_info();

public:
    bool can_kill_member();
    bool can_kill_enemy();
    float pick_distance();
    IC float start_pick_distance() const;
    bool fire_make_sense();

    virtual LPCSTR Name() const override;
    virtual bool feel_touch_contact(IGameObject* O) override;
    virtual bool feel_touch_on_contact(IGameObject* O) override;

    //флаги, какие действия совершал актер по отношению к сталкеру
    //(помог, атаковал и т.д.)
    Flags32 m_actor_relation_flags;

    // ALife
private:
    struct CTradeItem
    {
        CInventoryItem* m_item;
        ALife::_OBJECT_ID m_owner_id;
        ALife::_OBJECT_ID m_new_owner_id;

        IC CTradeItem(CInventoryItem* item, ALife::_OBJECT_ID owner_id, ALife::_OBJECT_ID new_owner_id)
        {
            m_item = item;
            m_owner_id = owner_id;
            m_new_owner_id = new_owner_id;
        }

        IC bool operator<(const CTradeItem& trade_item) const;
        IC bool operator==(u16 id) const;
    };

private:
    // Filled and read within one can_sell(), empty between.
    xr_vector<CTradeItem> m_temp_items;
    u32 m_total_money;
    bool m_can_select_weapon;

public:
    bool can_select_weapon() { return m_can_select_weapon; }
    void can_select_weapon(bool can) { m_can_select_weapon = can; }
    bool can_take(CInventoryItem const* item);

protected:
    u32 fill_items(CInventory& inventory, CGameObject* old_owner, ALife::_OBJECT_ID new_owner_id);

    IC void buy_item_virtual(CTradeItem& item);
    void attach_available_ammo(CWeapon* weapon);
    void choose_food();
    void choose_weapon(ALife::EWeaponPriorityType weapon_priority_type);
    void choose_medikit();
    void choose_detector();
    void choose_equipment();

    void select_items();

    void update_sell_info();
    bool tradable_item(CInventoryItem* inventory_item, const u16& current_owner_id);
    bool can_sell(CInventoryItem* item);

    bool non_conflicted(const CInventoryItem* item, const CWeapon* new_weapon) const;
    bool enough_ammo(const CWeapon* new_weapon) const;
    bool conflicted(
        const CInventoryItem* item, const CWeapon* new_weapon, bool new_wepon_enough_ammo, int new_weapon_rank) const;
    void update_conflicted(CInventoryItem* item, const CWeapon* new_weapon);
    void remove_personal_only_ammo(const CInventoryItem* item);
    void on_after_take(const CGameObject* object);
    virtual bool AllowItemToTrade(CInventoryItem const* item, const SInvItemPlace& place) const override;

public:
    IC CStalkerAnimationManager& animation() const;
    IC CStalkerPlanner& brain() const;
    IC CSightManager& sight() const;

private:
    CStalkerSoundDataVisitor* m_sound_user_data_visitor;

protected:
    virtual CSound_UserDataVisitor* create_sound_visitor() override;
    virtual CMemoryManager* create_memory_manager() override;
    virtual CMovementManager* create_movement_manager() override;

public:
    IC stalker_movement_manager_smart_cover& movement() const;
    virtual IFactoryObject* _construct() override;

private:
    IC bool frame_check(u32& frame);
    virtual bool natural_weapon() const override { return false; }
    virtual bool natural_detector() const override { return false; }
    virtual bool use_center_to_aim() const override;
    void process_enemies();

private:
    bool m_group_behaviour;

public:
    IC bool group_behaviour() const;
    virtual void update_range_fov(float& new_range, float& new_fov, float start_range, float start_fov) override;
    void update_object_handler();
    bool zoom_state() const;
    void react_on_grenades();
    void react_on_member_death();

private:
    CWeaponShotEffector* m_weapon_shot_effector;
    s32 m_weapon_shot_random_seed;

public:
    virtual void on_weapon_shot_start(CWeapon* weapon) override;
    virtual void on_weapon_shot_update() override;
    virtual void on_weapon_shot_stop() override;
    virtual void on_weapon_shot_remove(CWeapon* weapon) override;
    virtual void on_weapon_hide(CWeapon* weapon) override;
    IC CWeaponShotEffector& weapon_shot_effector() const;
    IC Fvector weapon_shot_effector_direction(const Fvector& current) const;
    virtual void UpdateCamera() override;
    virtual bool can_attach(const CInventoryItem* inventory_item) const override;

    void debug_planner(const script_planner* planner);

private:
    u32 m_pstl_min_queue_size_far;
    u32 m_pstl_max_queue_size_far;
    u32 m_pstl_min_queue_interval_far;
    u32 m_pstl_max_queue_interval_far;

    u32 m_pstl_min_queue_size_medium;
    u32 m_pstl_max_queue_size_medium;
    u32 m_pstl_min_queue_interval_medium;
    u32 m_pstl_max_queue_interval_medium;

    u32 m_pstl_min_queue_size_close;
    u32 m_pstl_max_queue_size_close;
    u32 m_pstl_min_queue_interval_close;
    u32 m_pstl_max_queue_interval_close;

    u32 m_shtg_min_queue_size_far;
    u32 m_shtg_max_queue_size_far;
    u32 m_shtg_min_queue_interval_far;
    u32 m_shtg_max_queue_interval_far;

    u32 m_shtg_min_queue_size_medium;
    u32 m_shtg_max_queue_size_medium;
    u32 m_shtg_min_queue_interval_medium;
    u32 m_shtg_max_queue_interval_medium;

    u32 m_shtg_min_queue_size_close;
    u32 m_shtg_max_queue_size_close;
    u32 m_shtg_min_queue_interval_close;
    u32 m_shtg_max_queue_interval_close;

    u32 m_snp_min_queue_size_far;
    u32 m_snp_max_queue_size_far;
    u32 m_snp_min_queue_interval_far;
    u32 m_snp_max_queue_interval_far;

    u32 m_snp_min_queue_size_medium;
    u32 m_snp_max_queue_size_medium;
    u32 m_snp_min_queue_interval_medium;
    u32 m_snp_max_queue_interval_medium;

    u32 m_snp_min_queue_size_close;
    u32 m_snp_max_queue_size_close;
    u32 m_snp_min_queue_interval_close;
    u32 m_snp_max_queue_interval_close;

    u32 m_mchg_min_queue_size_far;
    u32 m_mchg_max_queue_size_far;
    u32 m_mchg_min_queue_interval_far;
    u32 m_mchg_max_queue_interval_far;

    u32 m_mchg_min_queue_size_medium;
    u32 m_mchg_max_queue_size_medium;
    u32 m_mchg_min_queue_interval_medium;
    u32 m_mchg_max_queue_interval_medium;

    u32 m_mchg_min_queue_size_close;
    u32 m_mchg_max_queue_size_close;
    u32 m_mchg_min_queue_interval_close;
    u32 m_mchg_max_queue_interval_close;

    u32 m_auto_min_queue_size_far;
    u32 m_auto_max_queue_size_far;
    u32 m_auto_min_queue_interval_far;
    u32 m_auto_max_queue_interval_far;

    u32 m_auto_min_queue_size_medium;
    u32 m_auto_max_queue_size_medium;
    u32 m_auto_min_queue_interval_medium;
    u32 m_auto_max_queue_interval_medium;

    u32 m_auto_min_queue_size_close;
    u32 m_auto_max_queue_size_close;
    u32 m_auto_min_queue_interval_close;
    u32 m_auto_max_queue_interval_close;

    float m_pstl_queue_fire_dist_med;
    float m_pstl_queue_fire_dist_far;

    float m_shtg_queue_fire_dist_med;
    float m_shtg_queue_fire_dist_far;

    float m_snp_queue_fire_dist_med;
    float m_snp_queue_fire_dist_far;

    float m_mchg_queue_fire_dist_med;
    float m_mchg_queue_fire_dist_far;

    float m_auto_queue_fire_dist_med;
    float m_auto_queue_fire_dist_far;

public:
    IC u32 pstl_min_queue_size_far() const;
    IC u32 pstl_max_queue_size_far() const;
    IC u32 pstl_min_queue_interval_far() const;
    IC u32 pstl_max_queue_interval_far() const;

    IC u32 pstl_min_queue_size_medium() const;
    IC u32 pstl_max_queue_size_medium() const;
    IC u32 pstl_min_queue_interval_medium() const;
    IC u32 pstl_max_queue_interval_medium() const;

    IC u32 pstl_min_queue_size_close() const;
    IC u32 pstl_max_queue_size_close() const;
    IC u32 pstl_min_queue_interval_close() const;
    IC u32 pstl_max_queue_interval_close() const;

    IC u32 shtg_min_queue_size_far() const;
    IC u32 shtg_max_queue_size_far() const;
    IC u32 shtg_min_queue_interval_far() const;
    IC u32 shtg_max_queue_interval_far() const;

    IC u32 shtg_min_queue_size_medium() const;
    IC u32 shtg_max_queue_size_medium() const;
    IC u32 shtg_min_queue_interval_medium() const;
    IC u32 shtg_max_queue_interval_medium() const;

    IC u32 shtg_min_queue_size_close() const;
    IC u32 shtg_max_queue_size_close() const;
    IC u32 shtg_min_queue_interval_close() const;
    IC u32 shtg_max_queue_interval_close() const;

    IC u32 snp_min_queue_size_far() const;
    IC u32 snp_max_queue_size_far() const;
    IC u32 snp_min_queue_interval_far() const;
    IC u32 snp_max_queue_interval_far() const;

    IC u32 snp_min_queue_size_medium() const;
    IC u32 snp_max_queue_size_medium() const;
    IC u32 snp_min_queue_interval_medium() const;
    IC u32 snp_max_queue_interval_medium() const;

    IC u32 snp_min_queue_size_close() const;
    IC u32 snp_max_queue_size_close() const;
    IC u32 snp_min_queue_interval_close() const;
    IC u32 snp_max_queue_interval_close() const;

    IC u32 mchg_min_queue_size_far() const;
    IC u32 mchg_max_queue_size_far() const;
    IC u32 mchg_min_queue_interval_far() const;
    IC u32 mchg_max_queue_interval_far() const;

    IC u32 mchg_min_queue_size_medium() const;
    IC u32 mchg_max_queue_size_medium() const;
    IC u32 mchg_min_queue_interval_medium() const;
    IC u32 mchg_max_queue_interval_medium() const;

    IC u32 mchg_min_queue_size_close() const;
    IC u32 mchg_max_queue_size_close() const;
    IC u32 mchg_min_queue_interval_close() const;
    IC u32 mchg_max_queue_interval_close() const;

    IC u32 auto_min_queue_size_far() const;
    IC u32 auto_max_queue_size_far() const;
    IC u32 auto_min_queue_interval_far() const;
    IC u32 auto_max_queue_interval_far() const;

    IC u32 auto_min_queue_size_medium() const;
    IC u32 auto_max_queue_size_medium() const;
    IC u32 auto_min_queue_interval_medium() const;
    IC u32 auto_max_queue_interval_medium() const;

    IC u32 auto_min_queue_size_close() const;
    IC u32 auto_max_queue_size_close() const;
    IC u32 auto_min_queue_interval_close() const;
    IC u32 auto_max_queue_interval_close() const;

    IC float pstl_queue_fire_dist_med() const;
    IC float pstl_queue_fire_dist_far() const;

    IC float shtg_queue_fire_dist_med() const;
    IC float shtg_queue_fire_dist_far() const;

    IC float snp_queue_fire_dist_med() const;
    IC float snp_queue_fire_dist_far() const;

    IC float mchg_queue_fire_dist_med() const;
    IC float mchg_queue_fire_dist_far() const;

    IC float auto_queue_fire_dist_med() const;
    IC float auto_queue_fire_dist_far() const;

public:
    using on_best_cover_changed_delegate = Delegate<void(const CCoverPoint*, const CCoverPoint*)>;
    using HitCallback = Delegate<bool(SHit const*)>;

private:
    using cover_delegates = xr_vector<on_best_cover_changed_delegate>;

private:
    cover_delegates m_cover_delegates;
    const CCoverPoint* m_best_cover;
    float m_best_cover_value;
    bool m_best_cover_actual;
    bool m_best_cover_can_try_advance;
    const CCoverPoint* m_best_cover_advance_cover;

public:
    const CCoverPoint* find_best_cover(const Fvector& position_to_cover_from);

private:
    float best_cover_value(const Fvector& position_to_cover_from);
    void compute_enemy_distances(float& minimum_enemy_distance, float& maximum_enemy_distance);
    void update_best_cover_actuality(const Fvector& position_to_cover_from);
    void on_best_cover_changed(const CCoverPoint* new_cover, const CCoverPoint* old_cover);

public:
    void best_cover_invalidate();
    void best_cover_can_try_advance();
    const CCoverPoint* best_cover(const Fvector& position_to_cover_from);
    IC CCoverPoint const* const& current_best_cover() const;

public:
    void subscribe_on_best_cover_changed(const on_best_cover_changed_delegate& delegate);
    void unsubscribe_on_best_cover_changed(const on_best_cover_changed_delegate& delegate);

public:
    virtual void on_enemy_change(const CEntityAlive* enemy) override;
    virtual void on_restrictions_change() override;
    void on_cover_blocked(const CCoverPoint* cover);
    void on_danger_location_add(const CDangerLocation& location);
    void on_danger_location_remove(const CDangerLocation& location);

public:
    [[nodiscard]] bool can_sit() const override;
    void sat_down(Seat& seat) override;
    void got_up(Seat& seat, const Fvector& feet, const Fvector& velocity) override;
    void seat_pose_changed(Seat& seat) override;

protected:
    void think_in_seat() override;
    void ride() override;

private:
    MotionID m_seat_pose;

    MotionID seat_motion(bool& moves_body);

public:
    // How he is held by who kills him with a knife.
    struct Grip
    {
        const KnifeKill* kill{};
        u16 by{};
        u32 began{}; // of the clock of the game
        Fmatrix place{Fidentity}; // his pose is told from it
        bool mirrored{};
        bool low{}; // he sits or squats
        bool cries{}; // as the blade goes in: he was ready for a fight and saw who comes
        bool doomed{};
        bool dies{}; // of the blow that is dealt to him now
    };
    [[nodiscard]] bool held() const override;
    [[nodiscard]] bool can_be_held() const;
    [[nodiscard]] bool doomed() const; // the blade is in him
    [[nodiscard]] float weight_of_hold() const; // against his own motions
    void hold(const Grip& grip);
    void doom();
    // The blow he dies of. Nobody is told of the blade before it: neither the scripts nor the brain nor his squad.
    void finish(SHit& blow);
    void let_go();

private:
    struct HeldBody;
    std::unique_ptr<HeldBody> m_held;

    bool is_blade_in_him(const SHit& hit) const;
    void pose_held();
    void lose_hold();

public:
    void wounded(bool value);
    bool wounded(const CRestrictedObject* object) const;
    IC bool wounded() const;

private:
    CHandsMount<CAI_Stalker> m_hands{*this};

    // throwing grenades
private:
    // actuality parameters
    bool m_throw_actual;
    Fvector m_computed_object_position;
    Fvector m_computed_object_direction;
    // target parameters
    Fvector m_throw_target_position;
    ObjectRef<IGameObject> m_throw_ignore_object;
    // computed
    Fvector m_throw_position;
    Fvector m_throw_velocity;
    // collision prediction
    Fvector m_throw_collide_position;
    bool m_throw_enabled;

    u32 m_last_throw_time;
    u32 m_throw_time_interval;

public:
    IC const bool& throw_enabled();

private:
    bool m_can_throw_grenades;

public:
    IC const bool& can_throw_grenades() const;
    IC void can_throw_grenades(const bool& value);

private:
    void check_throw_trajectory(const float& throw_time);
    void throw_target_impl(const Fvector& position, IGameObject* throw_ignore_object);
    void compute_throw_miss(u32 const vertex_id);

public:
    virtual bool use_default_throw_force() override;
    virtual float missile_throw_force() override;
    virtual bool use_throw_randomness() override;
    void throw_target(const Fvector& position, IGameObject* throw_ignore_object);
    void throw_target(const Fvector& position, u32 const vertex_id, IGameObject* throw_ignore_object);
    IC const Fvector& throw_target() const;
    void update_throw_params();
    void on_throw_completed();
    IC const u32& last_throw_time() const;

    //////////////////////////////////////////////////////////////////////////
    // Critical Wounds
    //////////////////////////////////////////////////////////////////////////
private:
    virtual void load_critical_wound_bones() override;
    virtual bool critical_wound_external_conditions_suitable() override;
    virtual void critical_wounded_state_start() override;

    void fill_bones_body_parts(LPCSTR bone_id, const ECriticalWoundType& wound_type);

public:
    using CRITICAL_WOUND_WEIGHTS = xr_vector<float>;

private:
    CRITICAL_WOUND_WEIGHTS m_critical_wound_weights;

public:
    bool critically_wounded();
    IC const CRITICAL_WOUND_WEIGHTS& critical_wound_weights() const;

private:
    bool can_cry_enemy_is_wounded() const;
    void on_critical_wound_initiator(const CAI_Stalker* critically_wounded);
    void on_enemy_wounded_or_killed(const CAI_Stalker* wounded_or_killed);
    void notify_on_wounded_or_killed(IGameObject* object);
    void notify_on_wounded_or_killed();
    void remove_critical_hit();
    //////////////////////////////////////////////////////////////////////////
private:
    bool m_registered_in_combat_on_migration;

public:
    virtual void on_before_change_team() override;
    virtual void on_after_change_team() override;

public:
    virtual void create_anim_mov_ctrl(const BlendRef& b, Fmatrix* start_pose, bool local_animation) override;
    virtual void destroy_anim_mov_ctrl() override;

private:
    bool m_can_select_items;

public:
    IC const u32& throw_time_interval() const;

public:
    bool too_far_to_kill_enemy(const Fvector& position);

public:
    virtual float shedule_Scale() const override;

private:
    bool m_sniper_update_rate;
    bool m_sniper_fire_mode;

public:
    IC void sniper_update_rate(bool value);
    IC bool sniper_update_rate() const;
    IC void sniper_fire_mode(bool value);
    IC bool sniper_fire_mode() const;

private:
    shared_str m_aim_bone_id;

public:
    void aim_bone_id(shared_str const& bone_id);
    shared_str const& aim_bone_id() const;
    void aim_target(Fvector& result, const CGameObject* object);

private:
    HitCallback m_hit_callback;

public:
    IC void hit_callback(HitCallback const& callback);
    void use_smart_covers_only(bool value);
    bool use_smart_covers_only() const;

public:
    using EyeMatrixCallback = Delegate<void(Fmatrix&)>;

private:
    virtual bool AlwaysTheCrow() override;

public:
    IC void take_items_enabled(bool value);
    IC bool take_items_enabled() const;

    IC void death_sound_enabled(bool value);
    IC bool death_sound_enabled() const;

private:
    bool m_take_items_enabled;
    bool m_death_sound_enabled;

public:
    smart_cover::cover const* get_current_smart_cover();
    smart_cover::loophole const* get_current_loophole();
    bool can_fire_right_now();

public:
    using ignored_touched_objects_type = xr_vector<ObjectRef<IGameObject>>;
    inline ignored_touched_objects_type& ignored_touched_objects() { return m_ignored_touched_objects; }
    void generate_take_event(IGameObject const* const object) const;

private:
    ignored_touched_objects_type m_ignored_touched_objects;

    // Human NPC AI state, owned by the DaAi registry (da_ai_npc.cpp); null while the stalker has none.
    DaAi::NpcState* m_da_ai{};

public:
    DaAi::NpcState* da_ai() const { return m_da_ai; }
    void da_ai(DaAi::NpcState* state) { m_da_ai = state; }

private:
    DECLARE_SCRIPT_REGISTER_FUNCTION(CGameObject, CScriptActionPlannerExport);
};

#include "creature/ai/stalker/ai_stalker_inline.h"
