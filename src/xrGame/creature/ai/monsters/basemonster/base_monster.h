#pragma once

#include "creature/CustomMonster.h"
#include "creature/ai/monsters/monster_enemy_memory.h"
#include "creature/ai/monsters/monster_corpse_memory.h"
#include "creature/ai/monsters/monster_sound_memory.h"
#include "creature/ai/monsters/monster_hit_memory.h"
#include "creature/ai/monsters/monster_enemy_manager.h"
#include "creature/ai/monsters/monster_corpse_manager.h"
#include "player/step_manager.h"
#include "creature/ai/monsters/monster_event_manager.h"
#include "creature/ai/monsters/melee_checker.h"
#include "creature/ai/monsters/monster_morale.h"
#include "creature/ai/monsters/control_manager.h"
#include "creature/ai/monsters/ai_monster_utils.h"
#include "creature/ai/monsters/control_manager_custom.h"
#include "creature/ai/monsters/creature_part.h"
#include "creature/ai/monsters/ai_monster_shared_data.h"
#include "creature/ai/monsters/monster_aura.h"
#include "creature/ai/monsters/ai_monster_defs.h"
#include "creature/ai/monsters/control_com_defs.h"
#include "object/ai/perception/eye.h"
#include "item/InventoryOwner.h"
#include "xrEngine/ObjectRef.h"
#include "object/entity_alive.h"

#ifdef DEBUG
#include "creature/ai_debug_variables.h"
#endif

class CControlPathBuilder;
class CEntity;
class CEntityAlive;
class CGameObject;
class CInventoryItem;
class CItemManager;
class CPHDestroyable;
class CPHSynchronize;
class CParticlesObject;
class CParticlesPlayer;
class CPhysicsShellHolder;
class CSE_Abstract;
class CScriptEntity;
class CScriptEntityAction;
class ObjectPart;
class Seat;
struct GameEvent;
struct SHit;
namespace CreatureDrives { struct Kind; }
namespace Perception { struct Belief; }
namespace Perception { struct Estimate; }
namespace steering_behaviour { class manager; }

class CCharacterPhysicsSupport;
class CCoverEvaluatorFarFromEnemy;
class CCoverEvaluatorCloseToEnemy;
class CMonsterEventManager;
class CJumping;
class CControlledEntity;
class CMovementManager;
class CMonsterBrain;
class CAnomalyDetector;

class CControlAnimationBase;
class CControlMovementBase;
class CControlPathBuilderBase;
class CControlDirectionBase;
class CMonsterCoverManager;

class CMonsterHome;

// Lain: added
class CMonsterSquad;
class squad_grouping_behaviour;

#ifdef DEBUG
namespace debug
{
class text_tree;
}
#endif

class anti_aim_ability;
struct CreatureKind;

class CBaseMonster : public CCustomMonster, public CStepManager, public CInventoryOwner
{
protected:
    using inherited = CCustomMonster;

public:
    // The species is the preset of parts the creature is made of, unless its section names another.
    explicit CBaseMonster(pcstr species);
    ~CBaseMonster() override;

public:
    Feel::Sound* dcast_FeelSound() override { return this; }
    CCharacterPhysicsSupport* character_physics_support() override { return m_pPhysics_support; }
    const CCharacterPhysicsSupport* character_physics_support() const override { return m_pPhysics_support; }
    CPHDestroyable* ph_destroyable() override;
    CEntityAlive* cast_entity_alive() override { return this; }
    CEntity* cast_entity() override { return this; }
    CPhysicsShellHolder* cast_physics_shell_holder() override { return this; }
    CParticlesPlayer* cast_particles_player() override { return this; }
    CCustomMonster* cast_custom_monster() override { return this; }
    CScriptEntity* cast_script_entity() override { return this; }
    CBaseMonster* cast_base_monster() override { return this; }
    CGameObject* cast_game_object() override { return this; }
    CInventoryOwner* cast_inventory_owner() override { return nullptr; }

public:
    void renderable_Parts(SceneParts& parts) override;
    bool renderable_ShadowReceive() override { return TRUE; }
    void Die(IGameObject* who) override;
    void HitSignal(float amount, Fvector& vLocalDir, IGameObject* who, s16 element) override;
    void Hit(SHit* pHDS) override;
    void PHHit(SHit& H) override;
    void SelectAnimation(const Fvector& _view, const Fvector& _move, float speed) override;

    void Load(LPCSTR section) override;

    void PostLoad(LPCSTR section) override;

    IFactoryObject* _construct() override;

    bool net_Spawn(CSE_Abstract* DC) override;
    void net_Destroy() override;
    void net_Save(NET_Packet& P) override;
    bool net_SaveRelevant() override;
    void net_Export(NET_Packet& P) override;

    // save/load server serialization
    void save(NET_Packet& output_packet) override { inherited::save(output_packet); }
    void load(IReader& input_packet) override { inherited::load(input_packet); }
    void UpdateCL() override;
    void shedule_Update(u32 dt) override;
    void got_up(Seat& seat, const Fvector& feet, const Fvector& velocity) override;

    void Think() override;
    void reinit() override;
    void reload(LPCSTR section) override;

    virtual void init() {}
    void feel_sound_new(IGameObject* who, int type, const CSound_UserDataPtr& user_data,
        const Fvector& position, float power) override;
    Perception::Notice eye_notices(IGameObject& object) override;
    bool feel_touch_on_contact(IGameObject* O) override;
    bool feel_touch_contact(IGameObject*) override;

    bool useful(const CItemManager* manager, const CGameObject* object) const override;
    float evaluate(const CItemManager* manager, const CGameObject* object) const override;

    void OnEvent(const GameEvent& event) override;
    u16 PHGetSyncItemsNumber() override { return inherited::PHGetSyncItemsNumber(); }
    CPHSynchronize* PHGetSyncItem(u16 item) override { return inherited::PHGetSyncItem(item); }
    bool UsedAI_Locations() override { return inherited::UsedAI_Locations(); }
    const SRotation Orientation() const override { return inherited::Orientation(); }
    void on_restrictions_change() override;

    virtual void SetAttackEffector();

    virtual void update_fsm();

    virtual void post_fsm_update();
    void squad_notify();

    bool IsTalkEnabled() override { return false; }
    virtual void HitEntity(const CEntity* pEntity, float fDamage, float impulse, Fvector& dir,
        ALife::EHitType hit_type = ALife::eHitTypeWound, bool draw_hit_marks = true);

    void HitEntityInJump(const CEntity* pEntity);
    void on_before_sell(CInventoryItem* item) override;
    bool unlimited_ammo() override { return false; }

    float GetSatiety() { return 0.5f; }
    void ChangeSatiety(float v) {}

    // ---------------------------------------------------------------------------------
    // Process scripts
    // ---------------------------------------------------------------------------------
    bool bfAssignMovement(CScriptEntityAction* tpEntityAction) override;
    bool AssignGamePathIfNeeded(Fvector target_pos, u32 level_vertex);
    bool bfAssignObject(CScriptEntityAction* tpEntityAction) override;
    bool bfAssignWatch(CScriptEntityAction* tpEntityAction) override;
    bool bfAssignAnimation(CScriptEntityAction* tpEntityAction) override;
    bool bfAssignMonsterAction(CScriptEntityAction* tpEntityAction) override;
    bool bfAssignSound(CScriptEntityAction* tpEntityAction) override;

    void vfFinishAction(CScriptEntityAction* tpEntityAction) override;

    void ProcessScripts() override;

    CEntity* GetCurrentEnemy() override;
    CEntity* GetCurrentCorpse() override;
    int get_enemy_strength() override;

    void SetScriptControl(const bool bScriptControl, shared_str caSciptName) override;

    virtual void SetEnemy(const CEntityAlive* sent);
    bool m_force_real_speed;
    bool m_script_processing_active;
    bool m_script_state_must_execute;

    void jump(const Fvector& position, float factor);
    bool m_skip_transfer_enemy;
    IC void skip_transfer_enemy(bool value) { m_skip_transfer_enemy = value; }
    IC int Rank() { return m_rank; }
    //----------------------------------------------------------------------------------

    virtual void SetTurnAnimation(bool turn_left);

    // установка специфических анимаций
    void CheckSpecParams(u32 spec_params);
    virtual void LookPosition(Fvector to_point,
        float angular_speed =
            PI_DIV_3); // каждый монстр может по-разному реализвать эту функ (e.g. кровосос с поворотом головы и т.п.)

    // Team
    void ChangeTeam(int team, int squad, int group) override;

    // ---------------------------------------------------------------------------------
    // What it is made of
    // ---------------------------------------------------------------------------------
    // Known from Load on.
    [[nodiscard]] const CreatureKind& kind() const { return *m_kind; }

    // A part of any object is one of its object; every other class is looked for among what its kind gives a creature.
    template <class Part>
    [[nodiscard]] Part* part() const
    {
        if constexpr (std::is_base_of_v<ObjectPart, Part>)
            return inherited::part<Part>();
        else
        {
            for (const xr_unique_ptr<CreaturePart>& own : m_parts)
            {
                if (Part* const found = dynamic_cast<Part*>(own.get()))
                    return found;
            }
            return nullptr;
        }
    }

private:
    pcstr const m_species;
    const CreatureKind* m_kind{};
    xr_vector<xr_unique_ptr<CreaturePart>> m_parts;

    void take_hit(SHit* pHDS);

public:
    bool use_center_to_aim() const override;
    // ---------------------------------------------------------------------------------

    void event_on_step() override;
    void on_threaten_execute();
    // ---------------------------------------------------------------------------------
    // Memory
    void UpdateMemory();

    // Cover
    bool GetCoverFromEnemy(const Fvector& enemy_pos, Fvector& position, u32& vertex_id);
    bool GetCoverFromPoint(
        const Fvector& pos, Fvector& position, u32& vertex_id, float min_dist, float max_dist, float radius);
    bool GetCoverCloseToPoint(const Fvector& dest_pos, float min_dist, float max_dist, float deviation, float radius,
        Fvector& position, u32& vertex_id);

    // Movement Manager
protected:
    CControlPathBuilder* m_movement_manager;

protected:
    CMovementManager* create_movement_manager() override;
    std::span<const CreatureDrives::Kind* const> drive_kinds() const override;

    // members
public:
    void set_force_anti_aim(bool force_anti_aim) { m_force_anti_aim = force_anti_aim; }
    bool get_force_anti_aim() const { return m_force_anti_aim; }
    // --------------------------------------------------------------------------------------
    // Monster Settings
    ref_smem<SMonsterSettings> m_base_settings;
    ref_smem<SMonsterSettings> m_current_settings;

    void settings_read(CInifile const* ini, LPCSTR section, SMonsterSettings& data);
    void settings_load(LPCSTR section);
    void settings_overrides();

    SMonsterSettings& db() { return *(*m_current_settings); }
    // --------------------------------------------------------------------------------------

    CCharacterPhysicsSupport* m_pPhysics_support;

    CCoverEvaluatorFarFromEnemy* m_enemy_cover_evaluator;
    CCoverEvaluatorCloseToEnemy* m_cover_evaluator_close_point;

    // ---------------------------------------------------------------------------------
    xr_unique_ptr<CMonsterBrain> Brain;
    // ---------------------------------------------------------------------------------

    CMonsterEnemyMemory EnemyMemory;
    CMonsterSoundMemory SoundMemory;
    CMonsterCorpseMemory CorpseMemory;
    CMonsterHitMemory HitMemory;

    CMonsterEnemyManager EnemyMan;
    CMonsterCorpseManager CorpseMan;

    ObjectRef<const CEntityAlive> EatedCorpse;
    // Lain: added
    bool check_eated_corpse_draggable();
    bool is_base_monster_with_enemy() const override { return EnemyMan.get_enemy() != nullptr; }
    bool hear_dangerous_sound;
    bool hear_interesting_sound;

    // -----------------------------------------------------------------------------
    CMonsterEventManager EventMan;
    // -----------------------------------------------------------------------------

    CMeleeChecker MeleeChecker;
    CMonsterMorale Morale;

    // -----------------------------------------------------------------------------

    CMonsterCoverManager* CoverMan;

    // -----------------------------------------------------------------------------

    // Of a monster that a controller can take.
    xr_unique_ptr<CControlledEntity> m_controlled;

    // -----------------------------------------------------------------------------
    enum EMonsterType
    {
        eMonsterTypeUniversal = u32(0),
        eMonsterTypeIndoor,
        eMonsterTypeOutdoor,
    } m_monster_type;

    // -----------------------------------------------------------------------------
    // Home
    CMonsterHome* Home;

    // -----------------------------------------------------------------------------
    // Anomaly Detector
private:
    CAnomalyDetector* m_anomaly_detector;
    bool m_force_anti_aim;

public:
    CAnomalyDetector& anomaly_detector() { return (*m_anomaly_detector); }
    // -----------------------------------------------------------------------------

    //	//-----------------------------------------------------------------
    //	// Spawn Inventory Item
    //	//-----------------------------------------------------------------
    // private:
    //	LPCSTR					m_item_section;
    //	float					m_spawn_probability;

    //--------------------------------------------------------------------
    // Berserk
    //--------------------------------------------------------------------
public:
    u32 time_berserk_start;
    IC void set_berserk() { time_berserk_start = time(); }
    bool berserk_always;

    //--------------------------------------------------------------------
    // Panic Threshold (extension for scripts)
    //--------------------------------------------------------------------

    float m_default_panic_threshold;
    IC void set_custom_panic_threshold(float value);
    IC void set_default_panic_threshold();
    //--------------------------------------------------------------------

    //////////////////////////////////////////////////////////////////////////
    // -----------------------------------------------------------------------------
    // Special Services (refactoring needed)

    void on_kill_enemy(const CEntity* obj);
    void Hit_Psy(IGameObject* object, float value);
    void Hit_Wound(IGameObject* object, float value, const Fvector& dir, float impulse);
    CParticlesObject* PlayParticles(const shared_str& name, const Fvector& position, const Fvector& dir,
        BOOL auto_remove = TRUE, BOOL xformed = TRUE);
    void load_effector(LPCSTR section, LPCSTR line, SAttackEffector& effector);

    // --------------------------------------------------------------------------------------
    // Kill From Here
    // --------------------------------------------------------------------------------------
    // State flags
    bool m_bDamaged;
    bool m_bAngry;
    bool m_bGrowling;
    bool m_bAggressive;
    bool m_bSleep;
    bool m_bRunTurnLeft;
    bool m_bRunTurnRight;

    void set_aggressive(bool val = true) { m_bAggressive = val; }
    //---------------------------------------------------------------------------------------

    u32 m_prev_sound_type;
    u32 get_attack_rebuild_time();

    EAction CustomVelocityIndex2Action(u32 velocity_index) const;
    virtual void TranslateActionToPathParams();

    bool state_invisible;

    void set_action(EAction action);
    void set_state_sound(u32 type, bool once = false);
    IC void fall_asleep() { m_bSleep = true; }
    IC void wake_up() { m_bSleep = false; }
    // Temp
    u32 m_time_last_attack_success;
    int m_rank;
    float m_melee_rotation_factor;

private:
    bool ignore_collision_hit;
    bool has_protections_sect{};

public:
    IC void set_ignore_collision_hit(bool value) { ignore_collision_hit = value; }
    // -----------------------------------------------------------------------------
    //////////////////////////////////////////////////////////////////////////

public:
    CControl_Manager& control() { return (*m_control_manager); }
    CControlAnimationBase& anim() { return (*m_anim_base); }
    CControlMovementBase& move() { return (*m_move_base); }
    CControlPathBuilderBase& path() { return (*m_path_base); }
    CControlDirectionBase& dir() { return (*m_dir_base); }
    CControlManagerCustom& com_man() { return m_com_manager; }
    virtual bool check_start_conditions(ControlCom::EControlType);
    void on_activate_control(ControlCom::EControlType type);
protected:
    CControl_Manager* m_control_manager;

    CControlAnimationBase* m_anim_base;
    CControlMovementBase* m_move_base;
    CControlPathBuilderBase* m_path_base;
    CControlDirectionBase* m_dir_base;

    CControlManagerCustom m_com_manager;

    virtual void create_base_controls();

    //////////////////////////////////////////////////////////////////////////
    // Critical Wounded
    //////////////////////////////////////////////////////////////////////////
    enum
    {
        critical_wound_type_head = u32(0),
        critical_wound_type_torso,
        critical_wound_type_legs
    };

    void load_critical_wound_bones() override;
    bool critical_wound_external_conditions_suitable() override;
    void critical_wounded_state_start() override;

    void fill_bones_body_parts(LPCSTR body_part, CriticalWoundType wound_type);

    LPCSTR m_critical_wound_anim_head;
    LPCSTR m_critical_wound_anim_torso;
    LPCSTR m_critical_wound_anim_legs;

    //////////////////////////////////////////////////////////////////////////
public:
    pcstr get_monster_class_name() const { return m_species; }

//////////////////////////////////////////////////////////////////////////
// DEBUG stuff
#ifdef DEBUG

    template <class Type>
    bool get_debug_var(pcstr var_name, Type& result);

public:
    struct SDebugInfo
    {
        bool active;
        float x;
        float y;
        float delta_y;
        u32 color;
        u32 delimiter_color;

        SDebugInfo() : active(false) {}
        SDebugInfo(float px, float py, float dy, u32 c, u32 dc)
            : active(true), x(px), y(py), delta_y(dy), color(c), delimiter_color(dc)
        {
        }
    };

    u8 m_show_debug_info; // 0 - none, 1 - first column, 2 - second column
    void set_show_debug_info(u8 show = 1) { m_show_debug_info = show; }
    SDebugInfo show_debug_info();
    virtual void add_debug_info(debug::text_tree& root_s);

    void debug_fsm();
#endif

#ifdef _DEBUG
    virtual void debug_on_key(int key) {}
#endif
    //////////////////////////////////////////////////////////////////////////

public:
    bool is_jumping();
    bool can_be_seen() const;
    // Whether it has an enemy and comes at him.
    bool engages_enemy() const;
#ifdef DEBUG
    bool is_paused() const;
#endif

    //-------------------------------------------------------------------
    // CBaseMonster's      Steering Behaviour
    //-------------------------------------------------------------------
public:
    steering_behaviour::manager* get_steer_manager();

    float get_feel_enemy_who_just_hit_max_distance() { return m_feel_enemy_who_just_hit_max_distance; }
    float get_feel_enemy_who_made_sound_max_distance() { return m_feel_enemy_who_made_sound_max_distance; }
    float get_feel_enemy_max_distance() { return m_feel_enemy_max_distance; }

    // A creature that is omniscient goes for its enemy wherever he is; the others by what they see and were told.
    [[nodiscard]] bool omniscient() const { return m_omniscient; }
    [[nodiscard]] bool knows_place_of(const CEntityAlive& creature) const;
    // An enemy has just hit it from near by or was heard close.
    void on_enemy_at_hand();
    const Perception::Belief* belief(u16 id) const override { return EnemyMemory.belief(id); }
    void learn(const CEntityAlive& creature, const Perception::Estimate& word) override
    {
        EnemyMemory.learn(creature, word);
    }

    bool can_use_agressive_jump(const IGameObject* enemy) const;
private:
    steering_behaviour::manager* m_steer_manager;
    squad_grouping_behaviour* m_grouping_behaviour; // freed by manager

    void update_enemy_accessible_and_at_home_info();
    // updates position by applying little "pushing" force
    // so that monsters rarely intersect
    void update_pos_by_grouping_behaviour();
    TTime m_last_grouping_behaviour_update_tick;

    float m_feel_enemy_who_made_sound_max_distance;
    float m_feel_enemy_who_just_hit_max_distance;
    float m_feel_enemy_max_distance;
    bool m_omniscient{true};

    //-------------------------------------------------------------------
    // CBaseMonster's  Atack on Move Parameters
    //-------------------------------------------------------------------
public:
    struct attack_on_move_params_t
    {
        bool enabled;
        float max_go_close_time;
        float far_radius;
        float prepare_radius;
        float prepare_time;
        float attack_radius;
        float update_side_period;
        float prediction_factor;
    };

    bool can_attack_on_move();
    float get_attack_on_move_max_go_close_time();
    float get_attack_on_move_far_radius();
    float get_attack_on_move_attack_radius();
    float get_attack_on_move_update_side_period();
    float get_attack_on_move_prediction_factor();
    float get_attack_on_move_prepare_radius();
    float get_attack_on_move_prepare_time();

    bool enemy_accessible();
    bool at_home();

protected:
    attack_on_move_params_t m_attack_on_move_params;

public:
    template <class Type>
    Type override_if_debug(pcstr var_name, Type value);

    //-------------------------------------------------------------------
    // CBaseMonster's  Auras
    //-------------------------------------------------------------------
public:
    [[nodiscard]] Aura aura() override;
    void play_detector_sound();

private:
    monster_aura m_psy_aura;
    monster_aura m_radiation_aura;
    monster_aura m_fire_aura;
    monster_aura m_base_aura;

protected:
    //-------------------------------------------------------------------
    // CBaseMonster's  Anti-Aim Ability
    //-------------------------------------------------------------------
    anti_aim_ability* m_anti_aim;

    //-------------------------------------------------------------------
    // CBaseMonster's  protections
    //-------------------------------------------------------------------
    float m_fSkinArmor;
    float m_fHitFracMonster;

private:
    pcstr m_head_bone_name;
    pcstr m_left_eye_bone_name;
    pcstr m_right_eye_bone_name;
    shared_str m_section;

public:
    pcstr get_head_bone_name() const { return m_head_bone_name; }
    shared_str get_section() const { return m_section; }
    anti_aim_ability* get_anti_aim() { return m_anti_aim; }
    void on_attack_on_run_hit();
private:
    void update_eyes_visibility();
    float get_screen_space_coverage_diagonal();

    void GenerateNewOffsetFromLeader();
    u32 m_offset_from_leader_chosen_tick;
    Fvector m_offset_from_leader;

    // very special copies, used when pos is not on ai-map
    // in that situation m_action_target_node is close node
    Fvector m_action_target_pos;
    u32 m_action_target_node;

    TTime m_first_tick_enemy_inaccessible;
    TTime m_last_tick_enemy_inaccessible;
    TTime m_first_tick_object_not_at_home;

public:
    bool need_shotmark() const;
    bool is_relation_enemy(const CEntityAlive* other) const override;
};

//-------------------------------------------------------------------
// CBaseMonster's  debug template functions
//-------------------------------------------------------------------


#ifdef DEBUG
template <class Type>
bool CBaseMonster::get_debug_var(pcstr var_name, Type& result)
{
    string256 full_var_name;
    return ai_dbg::get_var(strconcat(full_var_name, get_monster_class_name(), "_", var_name), result);
}
#endif // DEBUG

template <class Type>
Type CBaseMonster::override_if_debug(pcstr var_name, Type value)
{
#ifdef DEBUG
    Type debug_value;
    return get_debug_var(var_name, debug_value) ? debug_value : value;
#else // DEBUG
    return value;
#endif // DEBUG
}

#include "creature/ai/monsters/basemonster/base_monster_inline.h"
