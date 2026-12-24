#pragma once

#include "xrEngine/ObjectRef.h"
#include "xrEngine/Feel_Touch.h"
#include "xrEngine/Feel_Sound.h"
#include "xrCore/AnyButLast.h"
#include "xrEngine/IInputReceiver.h"
#include "Include/xrRender/KinematicsAnimated.h"
#include "Actor_Flags.h"
#include "actor_defs.h"
#include "fire_disp_controller.h"
#include "da_aim_assist.h"
#include "player/PlayerCommand.h"
#include "xrEngine/xr_input.h"
#include "entity_alive.h"
#include "game_news.h"
#include "PHMovementControl.h"
#include "xrPhysics/PhysicsShell.h"
#include "InventoryOwner.h"
#include "HandsMount.h"
#include "xrEngine/StatGraph.h"
#include "PhraseDialogManager.h"
#include "xrUICore/ui_defs.h"

#include "step_manager.h"
#include "Common/world/BodyFrame.h"
#include "player/Gait.h"
#include "player/HandsHold.h"
#include "player/LandingRoll.h"
#include "player/PdaInHands.h"
#include "player/PlayerMovement.h"

using namespace ACTOR_DEFS;

struct InfoDefinition;
struct GAME_NEWS_DATA;
class CActorCondition;
class CCustomOutfit;
class CEncyclopediaRegistryWrapper;
class CGameTaskRegistryWrapper;
class CGameNewsRegistryWrapper;
class CCharacterPhysicsSupport;
class CameraClearance;
class CameraRig;

void ConfigureActorCameraYawRotation(float speedDegreesPerSecond, float durationSeconds);
void ConfigureActorCameraPitchRotation(float speedDegreesPerSecond, float durationSeconds);
// refs
class CCameraBase;
class CBlend;
class CWeaponList;
class CEffectorBobbing;
class CDaScriptCamEffector;
struct SShootingEffector;

struct SActorAdrenalineSaveState
{
    u32 sectionChecksum{};
    float remaining{};
    u16 objectId{u16(-1)};
};

struct SSleepEffector;
class CSleepEffectorPP;
class CInventoryBox;

class CHudItem;
class CArtefact;

struct SActorMotions;
class CActorCondition;
class SndShockEffector;
class CActorFollowerMngr;

struct CameraRecoil;
struct LedgeSearch;
class CCameraShotEffector;
class CActorInputHandler;

class CActorMemory;
class CActorStatisticMgr;
class HazardSense;

class CLocationManager;

class CActor : public CEntityAlive,
               public IInputReceiver,
               public Feel::Touch,
               public CInventoryOwner,
               public CPhraseDialogManager,
               public CStepManager,
               public Feel::Sound
#ifdef DEBUG
               ,
               public pureRender
#endif
{
    friend class CActorCondition;

private:
    using inherited = CEntityAlive;

public:
    CActor();
    virtual ~CActor();

public:
    virtual bool AlwaysTheCrow() { return true; }
    virtual CAttachmentOwner* cast_attachment_owner() { return this; }
    virtual CInventoryOwner* cast_inventory_owner() { return this; }
    virtual CActor* cast_actor() { return this; }
    virtual CGameObject* cast_game_object() { return this; }
    virtual IInputReceiver* cast_input_receiver() { return this; }
    virtual CCharacterPhysicsSupport* character_physics_support() { return m_pPhysics_support; }
    virtual CCharacterPhysicsSupport* character_physics_support() const { return m_pPhysics_support; }
    virtual CPHDestroyable* ph_destroyable();
public:
    virtual void Load(LPCSTR section);

    virtual void shedule_Update(u32 T);
    virtual void UpdateCL();

    virtual void OnEvent(const GameEvent& event);

    // Render
    void renderable_Parts(SceneParts& parts) override;
    void body_part(SceneParts& parts) { inherited::renderable_Parts(parts); }
    virtual bool renderable_ShadowGenerate();

    // First-person world shadow. The visible model is a legs-only mesh, so the caster is a
    // separate full-body copy driven by the very same skeleton.
    void update_shadow_caster(bool enabled);
    // Its parts: the model, then the weapon and the gear; none while there is no such shadow.
    std::span<const ScenePart> shadow_parts() const { return m_shadow_parts.all(); }
    // Those that cast in the light standing at `source`; carried_light: he carries it.
    std::span<const ScenePart> shadow_parts(const Fvector& source, bool carried_light) const;
    void drop_shadow_caster();
    void feel_sound_new(IGameObject* who, int type, const CSound_UserDataPtr& user_data,
        const Fvector& position, float power) override;
    virtual Feel::Sound* dcast_FeelSound() { return this; }
    float m_snd_noise;
#ifdef DEBUG
    virtual void OnRender();

#endif

public:
    virtual bool OnReceiveInfo(shared_str info_id) const;
    virtual void OnDisableInfo(shared_str info_id) const;

    virtual void NewPdaContact(CInventoryOwner*);
    virtual void LostPdaContact(CInventoryOwner*);

#ifdef DEBUG
    void DumpTasks();
#endif

protected:
    void LearnArticles(const InfoDefinition& info) const;

    struct SDefNewsMsg
    {
        GAME_NEWS_DATA news_data;
        u32 time;
        bool operator<(const SDefNewsMsg& other) const { return time > other.time; }
    };
    xr_vector<SDefNewsMsg> m_defferedMessages;
    void UpdateDefferedMessages();

public:
    void AddGameNews_deffered(GAME_NEWS_DATA&& news_data, u32 delay);
    virtual void AddGameNews(GAME_NEWS_DATA&& news_data);
    void ClearGameNews();

protected:
    CActorStatisticMgr* m_statistic_manager;

public:
    virtual void StartTalk(CInventoryOwner* talk_partner);
    void RunTalkDialog(CInventoryOwner* talk_partner, bool disable_break);
    CActorStatisticMgr& StatisticMgr() { return *m_statistic_manager; }
    CEncyclopediaRegistryWrapper* encyclopedia_registry;
    CGameNewsRegistryWrapper* game_news_registry;
    CCharacterPhysicsSupport* m_pPhysics_support;

    virtual LPCSTR Name() const { return CInventoryOwner::Name(); }
public:
    // PhraseDialogManager
    virtual void ReceivePhrase(DIALOG_SHARED_PTR& phrase_dialog);
    virtual void UpdateAvailableDialogs(CPhraseDialogManager* partner);
    virtual void TryToTalk();
    bool OnDialogSoundHandlerStart(CInventoryOwner* inv_owner, LPCSTR phrase);
    bool OnDialogSoundHandlerStop(CInventoryOwner* inv_owner);

    virtual void reinit();
    virtual void reload(LPCSTR section);
    virtual bool use_bolts() const;

    virtual void OnItemTake(CInventoryItem* inventory_item);

    virtual void OnItemRuck(CInventoryItem* inventory_item, const SInvItemPlace& previous_place);
    virtual void OnItemBelt(CInventoryItem* inventory_item, const SInvItemPlace& previous_place);

    virtual void OnItemDrop(CInventoryItem* inventory_item, bool just_before_destroy);
    virtual void OnItemDropUpdate();

    void MoveArtefactBelt(const CArtefact* artefact, bool on_belt);

    virtual void Die(IGameObject* who);
    virtual void Hit(SHit* pHDS);
    virtual void PHHit(SHit& H);
    virtual void HitSignal(float P, Fvector& vLocalDir, IGameObject* who, s16 element);
    void HitSector(IGameObject* who, IGameObject* weapon);
    // the damage indicator: where the hit came from, as hard as the health it took
    void DamageIndicate(const SHit& hit, float lost);
    void HitMark(float P, Fvector dir, IGameObject* who, s16 element, Fvector position_in_bone_space, float impulse,
        ALife::EHitType hit_type);

    void Feel_Grenade_Update(float rad);

    virtual float GetMass();
    virtual float Radius() const;
    virtual void g_PerformDrop();

    virtual bool use_default_throw_force();
    virtual float missile_throw_force();

    virtual bool unlimited_ammo();

    virtual bool NeedToDestroyObject() const;
    virtual ALife::_TIME_ID TimePassedAfterDeath() const;

public:
    //свойства артефактов
    virtual void UpdateArtefactsOnBeltAndOutfit();
    // What the belt, the helmet and the suit add or take over game_dt game seconds.
    void ApplyWornEffects(float game_dt);
    float HitArtefactsOnBelt(float hit_power, ALife::EHitType hit_type);
    float GetProtection_ArtefactsOnBelt(ALife::EHitType hit_type) const;

protected:
    //звук тяжелого дыхания
    ref_sound m_HeavyBreathSnd;
    ref_sound m_BloodSnd;
    ref_sound m_DangerSnd;

    xr_vector<const CArtefact*> m_ArtefactsOnBelt;
protected:
    // Death
    float m_hit_probability;
    s8 m_block_sprint_counter;

    // media
    SndShockEffector* m_sndShockEffector;
    xr_vector<ref_sound> sndHit[ALife::eHitTypeMax];
    AnyButLast m_hit_takes[ALife::eHitTypeMax];
    ref_sound sndDie[SND_DIE_COUNT];

    float m_fCamHeightFactor;

    // Dropping
    BOOL b_DropActivated;
    float f_DropPower;

    // random seed для Zoom mode
    s32 m_ZoomRndSeed;
    // random seed для Weapon Effector Shot
    s32 m_ShotRndSeed;

    bool m_bOutBorder;
    //сохраняет счетчик объектов в feel_touch, для которых необходимо обновлять размер колижена с актером
    u32 m_feel_touch_characters;

private:
    void SwitchOutBorder(bool new_border_state);

public:
    bool m_bAllowDeathRemove;

    void SetZoomRndSeed(s32 Seed = 0);
    s32 GetZoomRndSeed() { return m_ZoomRndSeed; };
    // What is held to the eye never stands still: `section` says how much it goes.
    void StartAimSway(const shared_str& section);
    void StopAimSway();
    void SetShotRndSeed(s32 Seed = 0);
    s32 GetShotRndSeed() { return m_ShotRndSeed; };
    void SetAdrenalineTime(float time);
    [[nodiscard]] static xr_vector<SActorAdrenalineSaveState> CollectAdrenalineSaveState();
    static void StageAdrenalineSaveState(const xr_vector<SActorAdrenalineSaveState>& state);
    static void ClearAdrenalineSaveState();
    static void ForgetAdrenalineSaveState(const CSE_Abstract& serverObject);
    void ConsumeAdrenalineSaveState(u16 objectId);
public:
    // A seat of an object (player/ActorSeat.cpp).
    void sat_down(Seat& seat) override;
    void got_up(Seat& seat, const Fvector& feet, const Fvector& velocity) override;
    void seat_view_changed(Seat& seat) override;
    void seat_pose_changed(Seat& seat) override;
    virtual bool can_attach(const CInventoryItem* inventory_item) const;

protected:
    // What he needs his hands for himself: a seat that leaves him none for a weapon, a ladder, a roll, a load.
    HandsHold m_seat_hands, m_ladder_hands, m_roll_hands, m_load_hands;
    PdaInHands m_pda{*this};

    // He asks for a seat of the object, or to be let out, looking where he looks.
    void UseSeats(Parts::Seats& seats);
    void LeaveSeat();
    void FinishHandsState();
    void LookFromSeat(Seat& seat, float fov);
    void SitOnSaved(IGameObject* object);
    [[nodiscard]] u16 SavedVehicle() const;
    // Whether his body is drawn as others see it.
    [[nodiscard]] bool IsBodySeen() const;

    void leave_holder();
    void ActorUse();
    void ActorCarry();

    enum class LookTurns : u8
    {
        Torso, // the spine and the head share the turn away from the legs
        Head, // a driver turns the head alone
    };

protected:
    BOOL m_bAnimTorsoPlayed;
    static void AnimTorsoPlayCallBack(CBlend* B);

    // Rotation
    SRotation r_torso;
    float r_torso_tgt_roll;
    //положение торса без воздействия эффекта отдачи оружия
    SRotation unaffected_r_torso;

    //ориентация модели
    float r_model_yaw_dest;
    float r_model_yaw; // orientation of model
    float r_model_yaw_delta; // effect on multiple "strafe"+"something"
    poses::LayerId m_look_turns[4]{}; // the spine from below, then the head
    LookTurns m_look_turns_kind{};

public:
    SActorMotions* m_anims;

    BlendRef m_current_legs_blend;
    BlendRef m_current_torso_blend;
    MotionID m_current_legs;
    MotionID m_current_torso;
    MotionID m_current_head;
    // Where the walk cycle stood the last time the actor was really moving, so a momentary stop
    // does not restart the legs from the middle of a stride.
    float m_legs_cycle_phase;
    u32 m_legs_cycle_phase_time;

    void DeclareLookTurns(LookTurns turns);
    void RenewLookTurns(); // after whatever changes where the actor looks

    virtual const SRotation Orientation() const { return r_torso; };
    void g_SetAnimation(u32 mstate_rl);
    void g_SetSprintAnimation(u32 mstate_rl, MotionID& head, MotionID& torso, MotionID& legs);

public:
    void OnHUDDraw(SceneParts& hands) override;
    BOOL HUDview() const;

    // visiblity
    virtual float ffGetFov() const { return 90.f; }
    virtual float ffGetRange() const { return 500.f; }
public:
    // The view of the world he is in: his effects lie over it.
    CameraRig& Cameras();
    // He looks through this camera in this frame.
    void see_through(const CCameraBase& camera);
    IC CCameraBase* cam_Active() { return cameras[cam_active]; }
    IC CCameraBase* cam_FirstEye() { return cameras[eacFirstEye]; }

    // Script-owned camera (the ledge climb, scenes): the one there is, and the one there is or a new one.
    CDaScriptCamEffector* script_cam();
    CDaScriptCamEffector* script_cam_init();
    void script_cam_remove();

    EActorCameras active_cam() const { return cam_active; } // KD: we need to know which cam is active outside actor methods
    virtual void cam_Set(EActorCameras style); //Alundaio: made public

protected:
    void cam_Update(float dt, float fFOV);
    void LookAroundEye(const Fmatrix& body, float height, float late, float fov);
    float RoomToLean(const Fmatrix& body, float height, float wanted, float fov) const;
    void PlaceEye(const Fmatrix& body, float height, float late);
    void camUpdateLadder(float dt);
    void cam_SetLadder();
    void cam_UnsetLadder();
    float currentFOV();

    // Cameras
    CCameraBase* cameras[eacMaxCam];
    std::unique_ptr<CameraClearance> m_around_eye;
    EActorCameras cam_active;
    float fPrevCamPos;
    Fvector vPrevCamDir;
    float fCurAVelocity;
    static float f_Ladder_cam_limit;

public:
    virtual void feel_touch_new(IGameObject* O);
    virtual void feel_touch_delete(IGameObject* O);
    virtual bool feel_touch_contact(IGameObject* O);
    virtual bool feel_touch_on_contact(IGameObject* O);

    CGameObject* ObjectWeLookingAt() { return m_pObjectWeLookingAt; }
    CInventoryOwner* PersonWeLookingAt() { return m_pPersonWeLookingAt; }
    pcstr GetDefaultActionForObject() const { return m_sDefaultObjAction.c_str(); }

protected:
    // One object under several types: the Use key may come before the next look, and then all of them are empty if it
    // is gone.
    ObjectRef<CGameObject> m_pUsableObject;
    // Person we're looking at
    ObjectRef<CInventoryOwner> m_pPersonWeLookingAt;
    ObjectRef<CGameObject> m_pObjectWeLookingAt;
    ObjectRef<CInventoryBox> m_pInvBoxWeLookingAt;

    // Tip for action for object we're looking at
    shared_str m_sDefaultObjAction;
    shared_str m_sCharacterUseAction;
    shared_str m_sDeadCharacterUseAction;
    shared_str m_sDeadCharacterUseOrDragAction;
    shared_str m_sDeadCharacterDontUseAction;
    shared_str m_sCarCharacterUseAction;
    shared_str m_sInventoryItemUseAction;
    shared_str m_sInventoryBoxUseAction;

    //	shared_str				m_quick_use_slots[4];
    //режим подбирания предметов
    bool m_bPickupMode;
    //расстояние (в метрах) на котором актер чувствует гранату (любую)
    float m_fFeelGrenadeRadius;
    float m_fFeelGrenadeTime; //время гранаты (сек) после которого актер чувствует гранату
    //расстояние подсветки предметов
    float m_fPickupInfoRadius;

    void PickUp(u16 id);
    void PickupModeUpdate();
    void PickupInfoDraw(IGameObject* object);
    void PickupModeUpdate_COD();

    //////////////////////////////////////////////////////////////////////////
    // Motions (передвижения актрера)
    //////////////////////////////////////////////////////////////////////////
public:
    // An update of the body: the movement is planned, the physics step goes by the plan (g_Physics), what has become of
    // it is settled. `wish` is what is asked for, as bits of EMoveCommand.
    void PlanMovement(u32 wish, Fvector& accel, float& jump, float dt);
    void SettleMovement(u32 wish, float dt);
    void g_cl_Orientate(u32 mstate_rl, float dt);
    // The torso looks where the camera does.
    void LookWithCamera();
    void g_Orientate(u32 mstate_rl, float dt);
    bool g_LadderOrient();
    // How far the player leans out right now: -1 full left .. 1 full right (the head roll).
    float LookoutFactor() const;
    void UpdateMotionIcon(u32 mstate_rl);

    float CameraHeight();
    // Alex ADD: for smooth crouch fix
    float CurrentHeight;
    void StopAnyMove();

    // The movement as bits of EMoveCommand.
    u32 MovingState() const { return m_movement.Bits(); }
    bool AnyMove() const { return MovingState() & mcAnyMove; }
    bool is_jump() const;

    [[nodiscard]]
    u32 GetWishfulBodyState() const;

    // The ledge before him.
    bool FindLedge(LedgeSearch& search);
    // Whoever begins a climb places the body until its end; one that forgets it lets him fall after half a second. False:
    // he cannot climb now, or does not any more.
    bool BeginClimb();
    bool ClimbTo(const Fvector& feet);
    bool EndClimb();
    bool EndClimb(const Fvector& feet);
    bool IsClimbing() const { return m_movement.Climbs(); }

protected:
    PlayerMovement m_movement;

    MoveSense SenseMovement(u32 wish);
    GaitLoad Burden(u32 state) const;
    // The view he walks by: the free one looks round without him.
    CCameraBase& LookCamera() { return *(eacFreeLook == cam_active ? cam_FirstEye() : cam_Active()); }
    BodyFrame WalkFrame();
    void AnswerMovement(u32 news);
    // The view gives a start with the first step of a new way.
    void ShakeStep(u32 begun, float scale);

public:
    // The actor in water (DESIGN2 section 4). The depth itself belongs to the movement
    // control; what lives here is the one-shot entry splash and the visor-droplet
    // accumulator that replaces the once-a-second Lua poll of r2_lenswater_val.
    void UpdateWaterFx();

protected:
    float m_water_drops{};
    float m_water_drops_pushed{};

    LandingRoll m_landing_roll;
    ref_sound m_fall_roll_snd;
    shared_str m_fall_roll_snd_name;

public:
    // Jump held on touchdown turns a survivable fall into a forward tumble that takes part of the impact (MODDING.md,
    // "Landing roll"). Nothing of it is saved.
    bool IsFallRolling() const { return m_movement.Rolls(); }
    bool FallRollAllowsCommand(int cmd) const;
    // debug = the fall_roll_test console command: the roll starts without a landing and the
    // log gets one line about the sound, so the tumble can be checked on a rig that cannot jump.
    bool StartFallRoll(bool debug = false);

    GaitSpeeds m_gait;
    float m_fBreath{0.2f};
    float m_fRecoilCoeff{1.0f};
    float m_fZoomInertion{};

public:
    Fvector GetMovementSpeed() { return NET_SavedAccel; };
    //////////////////////////////////////////////////////////////////////////
    // User input/output
    //////////////////////////////////////////////////////////////////////////
public:
    virtual void IR_OnMouseMove(float x, float y);
    virtual void IR_OnMouseWheel(float x, float y);

    virtual void IR_OnKeyboardPress(int dik);
    virtual void IR_OnKeyboardRelease(int dik);
    virtual void IR_OnKeyboardHold(int dik);

    void IR_OnControllerPress(int dik, const ControllerAxisState& state) override;
    void IR_OnControllerHold(int dik, const ControllerAxisState& state) override;

    void IR_OnControllerAttitudeChange(Fvector change) override;

    virtual float GetLookFactor();
    // A frame with something held to the eye. The breath held for it takes strength.
    void SteadyAim();
    // Nothing else can be taken into them.
    [[nodiscard]] bool AreHandsBusy() const;

private:
    // Whether the body takes the player's word for it now.
    bool Heeds(EGameActions action);
    void PressAction(EGameActions action, float depth);
    void HoldAction(EGameActions action, float depth);
    // A stick of the gamepad; false for any other action.
    bool HoldStick(EGameActions action, const ControllerAxisState& stick);

    // Every turn of the view comes here, in radians: the player's own, or the seat's.
    void TurnView(float right, float down);
    // The share of the full field of view in sight, which a turn is made smaller by.
    float LookZoom();
    // Nothing is asked for any more, whatever is still down.
    void ForgetMovement();
    // The body goes from its feet to a seat.
    void EndMovement();
    // Without a body, along the view; `way` is to the right, up and forward.
    void Fly(const Fvector& way);

    void UpdateGamepad(float dt);

    PlayerCommand m_command;
    CGamepadLook m_gamepad_look;
    CAimAssist m_aim_assist;
    float m_look_push{}, m_walk_push{}; // of the sticks in this frame, 0..1

    struct controller_feedback
    {
        float high_freq;
        float duration;
        float submit_time;
        float update_time;
        bool needs_update;
    } m_controller_feedback{};

private:
    CHandsMount<CActor> m_hands{*this};

public:
    virtual void g_WeaponBones(int& L, int& R1, int& R2);
    combat::IWeaponMount* weapon_mount() override { return &m_hands; }
    combat::Line line_of_fire(const Fvector& reach);
    bool may_fire() const;
    virtual BOOL g_State(SEntityState& state) const;
    virtual float GetWeaponAccuracy() const;
    bool IsZoomAimingMode() const { return m_bZoomAimingMode; }
    virtual float MaxCarryWeight() const;
    bool UnlimitedWeight() const override { return true; }
    float MaxWalkWeight() const;
    float get_additional_weight() const;

protected:
    CFireDispertionController m_fdisp_controller;
    //если актер целится в прицел
    void SetZoomAimingMode(bool val) { m_bZoomAimingMode = val; }
    bool m_bZoomAimingMode;

    //настройки аккуратности стрельбы
    //базовая дисперсия (когда игрок стоит на месте)
    float m_fDispBase;
    float m_fDispAim;
    // The shot effector took the recoil of a weapon held in one hand (on_weapon_shot_start).
    bool m_shot_one_hand{};
    //коэффициенты на сколько процентов увеличится базовая дисперсия
    //учитывает скорость актера
    float m_fDispVelFactor;
    //если актер бежит
    float m_fDispAccelFactor;
    //если актер сидит
    float m_fDispCrouchFactor;
    // crouch+no acceleration
    float m_fDispCrouchNoAccelFactor;

    Fvector m_vMissileOffset;

public:
    // Получение, и запись смещения для гранат
    Fvector GetMissileOffset() const;
    void SetMissileOffset(const Fvector& vNewOffset);

protected:
    //косточки используемые при стрельбе
    int m_r_hand;
    int m_l_finger1;
    int m_r_finger2;
    int m_head;
    int m_eye_left;
    int m_eye_right;

    int m_l_clavicle;
    int m_r_clavicle;
    int m_spine2;
    int m_spine1;
    int m_spine;
    int m_neck;

    //////////////////////////////////////////////////////////////////////////
    // Network
    //////////////////////////////////////////////////////////////////////////
    void ConvState(u32 mstate_rl, string128* buf);

public:
    virtual bool net_Spawn(CSE_Abstract* DC);
    virtual void net_Export(NET_Packet& P); // export to server
    virtual void net_Destroy();
    virtual void on_requested_spawn(IGameObject* object);
    // object serialization
    virtual void save(NET_Packet& output_packet);
    virtual void load(IReader& input_packet);
    virtual void net_Save(NET_Packet& P);
    virtual bool net_SaveRelevant();

protected:
    Fvector NET_SavedAccel;

    virtual bool can_validate_position_on_spawn() { return false; }

#ifdef DEBUG
    //---------------------------------------------
    virtual void OnRender_Network();
//---------------------------------------------
#endif

    //////////////////////////////////////////////////////////////////////////
    // Actor physics
    //////////////////////////////////////////////////////////////////////////
public:
    void g_Physics(Fvector& accel, float jump, float dt);
    // The place the step of this frame left the body at, for the camera and for whoever looks at the player after it.
    void FollowBody();
    virtual void ForceTransform(const Fmatrix& m);
    void ForceTransformAndDirection(const Fmatrix& m) override;
    void SetPhPosition(const Fmatrix& pos);
    virtual void MoveActor(Fvector NewPos, Fvector NewDir);

    virtual void SpawnAmmoForWeapon(CInventoryItem* pIItem);
    virtual void RemoveAmmoForWeapon(CInventoryItem* pIItem);
    virtual void spawn_supplies();
    virtual bool human_being() const { return true; }
    virtual shared_str GetDefaultVisualOutfit() const { return m_DefaultVisualOutfit; };
    virtual void SetDefaultVisualOutfit(shared_str DefaultOutfit) { m_DefaultVisualOutfit = DefaultOutfit; };
    virtual void UpdateAnimation() { g_SetAnimation(MovingState()); };
    virtual void ChangeVisual(shared_str NewVisual);
    virtual void OnChangeVisual();

    //////////////////////////////////////////////////////////////////////////
    // Controlled Routines
    //////////////////////////////////////////////////////////////////////////

    void set_input_external_handler(CActorInputHandler* handler);
    bool input_external_handler_installed() const { return (m_input_external_handler != 0); }
    IC void lock_accel_for(u32 time) { m_time_lock_accel = Device.dwTimeGlobal + time; }
private:
    CActorInputHandler* m_input_external_handler;
    u32 m_time_lock_accel;

    /////////////////////////////////////////
    // DEBUG INFO
protected:

    shared_str m_DefaultVisualOutfit;

    // First-person shadow caster: the model itself, its per-bone link into the actor's skeleton
    // and the world items that ride along with it. All of it exists only while the setting is on.
    IRenderVisual* m_shadow_caster{};
    shared_str m_shadow_caster_name;
    SceneParts m_shadow_parts; // of this frame

    shared_str shadow_caster_visual() const;
    void bind_shadow_caster(IKinematics* body);

#ifdef DEBUG
    friend class CLevelGraph;
#endif
    Fvector m_AutoPickUp_AABB;
    Fvector m_AutoPickUp_AABB_Offset;

    void Check_for_AutoPickUp();

private: // IPhysicsShellHolder
    void HideAllWeapons(bool hide) override;

public:
    void SetCantRunState(bool bSet);

private:
    CActorCondition* m_entity_condition;
    std::unique_ptr<HazardSense> m_hazards;

protected:
    virtual CEntityConditionSimple* create_entity_condition(CEntityConditionSimple* ec);

public:
    IC CActorCondition& conditions() const;
    HazardSense& hazards() const { return *m_hazards; }
    virtual IFactoryObject* _construct();
    virtual bool natural_weapon() const { return false; }
    virtual bool natural_detector() const { return false; }
    virtual bool use_center_to_aim() const;

public:

    virtual bool InventoryAllowSprint();
    virtual void OnNextWeaponSlot();
    virtual void OnPrevWeaponSlot();
    void SwitchNightVision();
    void SwitchNightVision(bool visionOn, bool useSounds = true);
    void RestoreNightVision();
    bool GetNightVisionStatus() const;
    void SwitchTorch();
    void StartKick();
    void EndKick();
    [[nodiscard]] bool IsKickActive() const;

public:
    virtual void on_weapon_shot_start(CWeapon* weapon);
    virtual void on_weapon_shot_update();
    virtual void on_weapon_shot_stop();
    virtual void on_weapon_shot_remove(CWeapon* weapon);
    virtual void on_weapon_hide(CWeapon* weapon);
    Fvector weapon_recoil_delta_angle();
    Fvector weapon_recoil_last_delta();

protected:
    virtual void update_camera(CCameraShotEffector* effector);
    // step manager
    virtual bool is_on_ground();

private:
    CActorMemory* m_memory;

public:
    IC CActorMemory& memory() const
    {
        VERIFY(m_memory);
        return (*m_memory);
    };

    void OnDifficultyChanged();

    IC float HitProbability() { return m_hit_probability; }
    virtual CVisualMemoryManager* visual_memory() const;

    virtual bool BonePassBullet(int boneID);
    virtual void On_B_NotCurrentEntity();

private:
    collide::rq_results RQR;
    BOOL CanPickItem(const CFrustum& frustum, const Fvector& from, IGameObject* item);
    xr_vector<ISpatial*> ISpatialResult;

private:
    CLocationManager* m_location_manager;

public:
    IC const CLocationManager& locations() const
    {
        VERIFY(m_location_manager);
        return (*m_location_manager);
    }

private:
    ALife::_OBJECT_ID m_saved_vehicle;

public:
    virtual bool register_schedule() const { return false; }
    virtual bool is_ai_obstacle() const;

    float GetRestoreSpeed(ALife::EConditionRestoreType const& type);

public:
    virtual void On_SetEntity();
    virtual void On_LostEntity(){};

    void DisableHitMarks(bool disable) { m_disabled_hitmarks = disable; };
    bool DisableHitMarks() { return m_disabled_hitmarks; };
    void set_inventory_disabled(bool is_disabled) { m_inventory_disabled = is_disabled; }
    bool inventory_disabled() const { return m_inventory_disabled; }
private:
    bool m_disabled_hitmarks;
    bool m_inventory_disabled;

private:
    DECLARE_SCRIPT_REGISTER_FUNCTION(CGameObject);
};

IC CActorCondition& CActor::conditions() const
{
    VERIFY(m_entity_condition);
    return (*m_entity_condition);
}

extern Fvector g_start_position;
extern int g_start_game_vertex_id;
extern CActor* g_actor;
CActor* Actor();
