#pragma once

#include "xrEngine/ObjectRef.h"
#include "xrEngine/Feel_Touch.h"
#include "xrEngine/Feel_Sound.h"
#include "xrCore/AnyButLast.h"
#include "xrEngine/IInputReceiver.h"
#include "Include/xrRender/KinematicsAnimated.h"
#include "base/actor_defs.h"
#include "item/fire_disp_controller.h"
#include "player/da_aim_assist.h"
#include "player/PlayerCommand.h"
#include "xrEngine/xr_input.h"
#include "object/entity_alive.h"
#include "alife/game_news.h"
#include "xrPhysics/PhysicsShell.h"
#include "item/InventoryOwner.h"
#include "object/IPlayer.h"
#include "object/dangling_parts.h"
#include "item/HandsMount.h"
#include "xrEngine/StatGraph.h"
#include "player/PhraseDialogManager.h"
#include "xrUICore/ui_defs.h"

#include "player/step_manager.h"
#include "Common/world/BodyFrame.h"
#include "player/Adrenaline.h"
#include "player/Gait.h"
#include "player/Handling.h"
#include "item/HandsHold.h"
#include "player/HitRumble.h"
#include "player/LandingRoll.h"
#include "player/RollMotion.h"
#include "player/ParkourAct.h"
#include "player/PosedBody.h"
#include "player/InteractionFocus.h"
#include "player/WeaponPosture.h"
#include "player/PdaInHands.h"
#include "player/PlayerMovement.h"
#include "object/Entity.h"
#include "object/GameObject.h"
#include "player/PhraseDialog.h"
#include "base/alife_space.h"

class CAttachmentOwner;
class CEntityConditionSimple;
class CInventoryItem;
class CPHDestroyable;
class CSE_Abstract;
class CVisualMemoryManager;
class CWeapon;
class Seat;
struct GameEvent;
struct SHit;
struct SInvItemPlace;
namespace combat { class IWeaponMount; }
namespace combat { struct Line; }
namespace vitals { struct Worn; }

using namespace ACTOR_DEFS;

struct InfoDefinition;
struct GAME_NEWS_DATA;
class CActorCondition;
class CCustomOutfit;
class CWeaponKnife;
class KnifePrey;
class CEncyclopediaRegistryWrapper;
class CGameTaskRegistryWrapper;
class CGameNewsRegistryWrapper;
class CCharacterPhysicsSupport;
class CameraClearance;
class CameraRig;
namespace Parts
{
class Seats;
}

void ConfigureActorCameraYawRotation(float speedDegreesPerSecond, float durationSeconds);
void ConfigureActorCameraPitchRotation(float speedDegreesPerSecond, float durationSeconds);
// refs
class CCameraBase;
class CBlend;
class CWeaponList;
class CEffectorBobbing;
class CDaScriptCamEffector;
struct SShootingEffector;

class CInventoryBox;

class CHudItem;
class CArtefact;

struct SActorMotions;
class CActorCondition;
class SndShockEffector;
class CActorFollowerMngr;

struct CameraRecoil;
struct hud_body;
class CCameraShotEffector;
class CActorInputHandler;

class CActorMemory;
class CActorStatisticMgr;
class HazardSense;
class LessonsTold;
class NamedBoosters;
class QuickSlots;

class CLocationManager;

class CActor : public CEntityAlive,
               public IInputReceiver,
               public Feel::Touch,
               public CInventoryOwner,
               public CPhraseDialogManager,
               public CStepManager,
               public Feel::Sound,
               public IPlayer
{
    friend class CActorCondition;

private:
    using inherited = CEntityAlive;

public:
    CActor();
    virtual ~CActor();

public:
    virtual bool AlwaysTheCrow() override { return true; }
    virtual CAttachmentOwner* cast_attachment_owner() override { return this; }
    virtual CInventoryOwner* cast_inventory_owner() override { return this; }
    virtual CActor* cast_actor() override { return this; }
    virtual CGameObject* cast_game_object() override { return this; }

    CEntityAlive& body() override { return *this; }
    const CEntityAlive& body() const override { return *this; }
    CInventoryOwner& carrier() override { return *this; }
    void DropShell() override;
    virtual IInputReceiver* cast_input_receiver() override { return this; }
    virtual CCharacterPhysicsSupport* character_physics_support() override { return m_pPhysics_support; }
    virtual CCharacterPhysicsSupport* character_physics_support() const override { return m_pPhysics_support; }
    virtual CPHDestroyable* ph_destroyable() override;
public:
    virtual void Load(LPCSTR section) override;

    virtual void shedule_Update(u32 T) override;
    virtual void UpdateCL() override;

    virtual void OnEvent(const GameEvent& event) override;

    // Render
    void renderable_Parts(SceneParts& parts) override;
    void body_part(SceneParts& parts) { inherited::renderable_Parts(parts); }
    virtual bool renderable_ShadowGenerate() override;

    // First-person world shadow. The visible model is a legs-only mesh, so the caster is a
    // separate full-body copy driven by the very same skeleton.
    void update_shadow_caster(bool enabled);
    // Its parts: the model, then the weapon and the gear; none while there is no such shadow.
    std::span<const ScenePart> shadow_parts() const { return m_shadow_parts.all(); }
    // Those that cast in the light standing at `source`; carried_light: he carries it.
    std::span<const ScenePart> shadow_parts(const Fvector& source, bool carried_light) const;
    void drop_shadow_caster();

    // Somebody stands him for a picture (the photo mode): the figure that casts his shadow is shown whole, in place of the
    // body without a head and of the hands the player sees of himself.
    class Sitter
    {
    public:
        virtual bool Casts() const = 0; // he is in the picture at all
        virtual bool Seen() const = 0; // and not only by his shadow
        virtual bool Armed() const = 0;
        // The figure before its bones are laid; `made`: it is a new one, in the pose of the body.
        virtual void Pose(IKinematics& figure, IKinematics& body, bool made) = 0;
        // Where a part stands: the first is the figure, the rest is what it carries. `stood`: the place of the body.
        virtual void Place(IKinematics& figure, IKinematics& body, const Fmatrix& stood, u32 part, Fmatrix& place) const = 0;

    protected:
        ~Sitter() = default;
    };
    void SitFor(Sitter* sitter);
    const Sitter* SitsFor() const { return m_sitter; }
    // The model of the figure.
    shared_str FigureVisual() const;
    void feel_sound_new(IGameObject* who, int type, const CSound_UserDataPtr& user_data,
        const Fvector& position, float power) override;
    virtual Feel::Sound* dcast_FeelSound() override { return this; }
    float m_snd_noise;

public:
    virtual bool OnReceiveInfo(shared_str info_id) const override;
    virtual void OnDisableInfo(shared_str info_id) const override;

    virtual void NewPdaContact(CInventoryOwner*) override;
    virtual void LostPdaContact(CInventoryOwner*) override;

protected:
    void LearnArticles(const InfoDefinition& info) const;

    struct SDefNewsMsg
    {
        GAME_NEWS_DATA news_data;
        u32 time;
        bool operator<(const SDefNewsMsg& other) const { return time > other.time; }
    };
    xr_vector<SDefNewsMsg> m_defferedMessages;
    u32 m_last_news_shown{};
    void UpdateDefferedMessages();

public:
    void AddGameNews_deffered(GAME_NEWS_DATA&& news_data, u32 delay);
    // `shown` false: it goes to the log of the PDA alone.
    virtual void AddGameNews(GAME_NEWS_DATA&& news_data, bool shown = true);
    u32 last_news_shown() const { return m_last_news_shown; } // dwTimeGlobal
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
    DanglingParts m_dangling;

    virtual LPCSTR Name() const override { return CInventoryOwner::Name(); }
public:
    // PhraseDialogManager
    virtual void ReceivePhrase(DIALOG_SHARED_PTR& phrase_dialog) override;
    virtual void UpdateAvailableDialogs(CPhraseDialogManager* partner) override;

    virtual void reinit() override;
    virtual void reload(LPCSTR section) override;
    virtual bool use_bolts() const override;

    virtual void OnItemTake(CInventoryItem* inventory_item) override;

    virtual void OnItemRuck(CInventoryItem* inventory_item, const SInvItemPlace& previous_place) override;
    virtual void OnItemBelt(CInventoryItem* inventory_item, const SInvItemPlace& previous_place) override;

    virtual void OnItemDrop(CInventoryItem* inventory_item, bool just_before_destroy) override;
    virtual void OnItemDropUpdate() override;

    void MoveArtefactBelt(const CArtefact* artefact, bool on_belt);

    virtual void Die(IGameObject* who) override;
    virtual void Hit(SHit* pHDS) override;
    virtual void PHHit(SHit& H) override;
    virtual void HitSignal(float P, Fvector& vLocalDir, IGameObject* who, s16 element) override;
    void HitSector(IGameObject* who, IGameObject* weapon);
    // the damage indicator: where the hit came from, as hard as the health it took
    void DamageIndicate(const SHit& hit, float lost);
    void HitMark(float P, Fvector dir, IGameObject* who, s16 element, Fvector position_in_bone_space, float impulse,
        ALife::EHitType hit_type);

    void Feel_Grenade_Update(float rad);

    virtual float GetMass() override;
    virtual float Radius() const override;
    virtual void g_PerformDrop();

    virtual bool use_default_throw_force() override;
    virtual float missile_throw_force() override;

    virtual bool unlimited_ammo() override;

    virtual bool NeedToDestroyObject() const override;
    virtual ALife::_TIME_ID TimePassedAfterDeath() const;

public:
    //свойства артефактов
    virtual void UpdateArtefactsOnBeltAndOutfit();
    // What acts on him of the things he wears, as they are now.
    void CollectWorn(xr_vector<vitals::Worn>& worn) const;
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

    void SetZoomRndSeed(s32 Seed = 0) override;
    s32 GetZoomRndSeed() const override { return m_ZoomRndSeed; }
    // What is held to the eye never stands still: `section` says how much it goes.
    void StartAimSway(const shared_str& section) override;
    void StopAimSway() override;
    void SetShotRndSeed(s32 Seed = 0) override;
    s32 GetShotRndSeed() const override { return m_ShotRndSeed; }
    [[nodiscard]] Adrenaline& adrenaline() { return m_adrenaline; }
    [[nodiscard]] const Adrenaline& adrenaline() const { return m_adrenaline; }
public:
    // A seat of an object (player/ActorSeat.cpp).
    void sat_down(Seat& seat) override;
    void got_up(Seat& seat, const Fvector& feet, const Fvector& velocity) override;
    void seat_view_changed(Seat& seat) override;
    virtual bool can_attach(const CInventoryItem* inventory_item) const override;

protected:
    // What he needs his hands for himself: a seat that leaves him none for a weapon, a ladder, a roll, a load.
    HandsHold m_seat_hands, m_ladder_hands, m_roll_hands, m_parkour_hands, m_load_hands;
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
    void UsePointed();
    void ActorCarry();
    // Takes hold of what the crosshair points at; false: it is not carried.
    bool CarryPointed();
    // A gamepad has one button for both: held on a body it drags the body away, let go before that it is the usual use.
    [[nodiscard]] bool PointsAtBodyToDrag();
    void HoldUse();
    // Whether the button was held on a body.
    bool LetUseGo();
    float m_use_held{-1.f}; // seconds; less than 0: it is not held on a body

    // The key of the reload, held, puts away what is in the hands. A tap reloads, and it is known by its release.
    void HoldReload();
    void LetReloadGo();
    [[nodiscard]] bool HandsHoldItem() const;
    void PutHeldItemAway();
    float m_reload_held{-1.f}; // seconds; less than 0: nothing waits for its release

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

private:
    // The clip the legs are to change to, and the time of the game when it comes at the latest.
    struct LegsWait
    {
        MotionID wish;
        float until{};
    };
    LegsWait m_legs_wait;
    u32 m_legs_state{}; // the movement their clip began with
    bool m_torso_in_step{};
    bool m_gaits_asked{};

    void AskGaits(IKinematicsAnimated& model);
    MotionID LegsInStep(IKinematicsAnimated& model, MotionID wish, u32 state);

public:
    void DeclareLookTurns(LookTurns turns);
    void RenewLookTurns(); // after whatever changes where the actor looks

    virtual const SRotation Orientation() const override { return r_torso; };
    void g_SetAnimation(u32 mstate_rl);
    void g_SetSprintAnimation(u32 mstate_rl, MotionID& head, MotionID& torso, MotionID& legs);

public:
    void OnHUDDraw(SceneParts& hands) override;
    BOOL HUDview() const override;

    // visiblity
    virtual float ffGetFov() const override { return 90.f; }
    virtual float ffGetRange() const override { return 500.f; }
public:
    // The view of the world he is in: his effects lie over it.
    CameraRig& Cameras() override;
    // He looks through this camera in this frame.
    void see_through(const CCameraBase& camera);
    IC CCameraBase* cam_Active() { return cameras[cam_active]; }
    IC CCameraBase* cam_FirstEye() { return cameras[eacFirstEye]; }
    IC CCameraBase* cam_LookAt() { return cameras[eacLookAt]; }

    // Script-owned camera (the ledge climb, scenes): the one there is, and the one there is or a new one.
    CDaScriptCamEffector* script_cam();
    CDaScriptCamEffector* script_cam_init() override;
    void script_cam_remove();

    EActorCameras active_cam() const { return cam_active; } // KD: we need to know which cam is active outside actor methods
    virtual void cam_Set(EActorCameras style); //Alundaio: made public
    // The view is his from the moment he is there: scripts ask for it before the first frame of his.
    void TakeView();

protected:
    void cam_Update(float dt, float fFOV);
    void LookAroundEye(const Fmatrix& body, float height, float ahead, float late, float fov);
    float RoomToLean(const Fmatrix& body, float height, float wanted, float fov) const;
    void PlaceEye(const Fmatrix& body, float height, float late);
    void camUpdateLadder(float dt);
    void cam_SetLadder();
    void cam_UnsetLadder();
    float currentFOV();

    // Cameras
    CCameraBase* cameras[eacMaxCam];
    std::unique_ptr<CameraClearance> m_around_eye, m_around_body;
    EActorCameras cam_active;
    float fPrevCamPos;
    Fvector vPrevCamDir;
    float fCurAVelocity;
    static float f_Ladder_cam_limit;

public:
    virtual void feel_touch_new(IGameObject* O) override;
    virtual void feel_touch_delete(IGameObject* O) override;
    virtual bool feel_touch_contact(IGameObject* O) override;
    virtual bool feel_touch_on_contact(IGameObject* O) override;

    // What he looks at and what his hands would take.
    [[nodiscard]] const InteractionFocus& focus() const { return m_focus; }
    [[nodiscard]] const Handling& handling() const { return m_handling; }
    // What his hands say to the people about him.
    [[nodiscard]] const WeaponPosture& posture() const { return m_posture; }

protected:
    InteractionFocus m_focus{*this};
    Handling m_handling;
    WeaponPosture m_posture;
    //режим подбирания предметов
    bool m_bPickupMode;
    //расстояние (в метрах) на котором актер чувствует гранату (любую)
    float m_fFeelGrenadeRadius;
    float m_fFeelGrenadeTime; //время гранаты (сек) после которого актер чувствует гранату
    //расстояние подсветки предметов
    float m_fPickupInfoRadius;

    void PickUp(u16 id);
    // Takes the item of the focus while the Use key asks for one.
    void TakeFocusedItem();
    static void DrawItemName(CInventoryItem& item);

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
    float LookoutFactor() const override;
    void UpdateMotionIcon(u32 mstate_rl);

    float CameraHeight();
    float StandingEyeHeight();
    // Alex ADD: for smooth crouch fix
    float CurrentHeight;
    void StopAnyMove();

    // The movement as bits of EMoveCommand.
    u32 MovingState() const override { return m_movement.Bits(); }
    bool AnyMove() const override { return MovingState() & mcAnyMove; }
    bool is_jump() const;

    [[nodiscard]]
    u32 GetWishfulBodyState() const;

    bool IsClimbing() const { return m_movement.Climbs(); }

protected:
    PlayerMovement m_movement;

    MoveSense SenseMovement();
    GaitLoad Burden(u32 state) const;
    // The view he walks by: the free one looks round without him.
    CCameraBase& LookCamera() { return *(eacFreeLook == cam_active ? cam_FirstEye() : cam_Active()); }
    BodyFrame WalkFrame();
    // Where he looks. A roll turns the view over; he himself looks where he rolls.
    Fvector WayOfLook() { return m_movement.Rolls() ? WalkFrame().forward : LookCamera().pose.forward(); }
    void AnswerMovement(u32 news);
    // The view gives a start with the first step of a new way, where the content has an effect for it.
    void FindShakingSteps();
    void ShakeStep(u32 begun, float scale);
    u32 m_shaking_steps{}; // bits of EMoveCommand

    LandingRoll m_landing_roll;
    RollMotion m_roll_motion;
    RollMotion::Start m_roll_start;
    Fvector m_roll_from{}; // where he touched the ground
    float m_roll_stands{1.f}; // 1 when he is to end it upright, 0 when there is room for a crouch only
    PosedBody m_posed_body; // of a roll and of the parkour
    // The pose of the roll at this moment.
    [[nodiscard]] BodyPose RollNow() const;
    void EndFallRoll();
    ref_sound m_fall_roll_snd;
    shared_str m_fall_roll_snd_name;

    // The parkour (MODDING.md, "Parkour"). An obstacle is looked for when the jump is asked for, in the air while its key is
    // down, and before who walks into what is higher than a stair.
    struct ActPose
    {
        Fmatrix frame; // the pose is told from it
        BodyPose pose;
        float weight;
        bool leads; // the view too
    };
    Parkour m_parkour;
    ParkourAct m_act;
    float m_parkour_waits{}; // seconds until who has asked for a jump on the run is by the obstacle
    float m_parkour_due{}; // and until one is looked for again
    ref_sound m_parkour_sounds[u32(ParkourMove::Sign::Count)];
    ref_sound m_slide_sound;
    // Takes from the wish what the parkour has answered.
    u32 PlanParkour(u32 wish, const MoveSense& sense, float dt);
    std::optional<Parkour::Choice> LookForObstacle(bool by_itself, float lowest, bool logs);
    bool BeginParkour(const Parkour::Choice& choice, const MoveSense& sense);
    // Something has come to where he goes: he goes no farther.
    bool IsActBarred(float dt);
    bool HasRoomFor(Stance stance, const Fvector& feet, const Fmatrix& frame, const IGameObject* partner = nullptr);
    void SetDown(const Fvector& feet, Stance stance);
    void EndParkour(u32 wish);
    bool BeginSlide(u32 wish, const MoveSense& sense);
    void GoOnSliding(const MoveSense& sense, float dt);
    void HearAct();
    void LeaveAct();
    void DropAct();
    [[nodiscard]] std::optional<ActPose> PoseOfAct() const;
    void ShowAct(const ActPose& act, const Fvector& seen_from);
    // How far he may look round now, if anything keeps him from it.
    const LookLimit* LookNow() const;
    float OffTheWay(float yaw) const; // of a camera
    void HoldLook(const LookLimit& limit, float dt);
    void LookByAct(const ActPose& act, float fov, float dt);
    Fvector EyeLate(float dt);
    void BeginEyeOfAct();

    // The kills with a knife (MODDING.md, "Knife kills").
    struct Prey
    {
        KnifePrey* man;
        KnifeKill::Side side;
        KnifeKill::Man how;
        bool ready; // for a fight, and does not have his back to the player
        Fvector way; // flat, from the player to him
    };
    struct KillPlan
    {
        Prey prey;
        const KnifeKill* kill;
        Fmatrix his, own; // where the two stand
        bool mirrored;
    };
    KnifeKills m_knife_kills;
    u32 m_kill_looked{};
    bool m_kill_waits{};
    std::optional<Prey> LookForPrey();
    // Or else says why there is none.
    std::optional<KillPlan> PlanKill(float chance, pcstr& why);
    KnifePrey* HeldPrey() const;
    void GoOnKilling(u32 wish);
    void StickKnife(KnifePrey& prey);
    void PullKnife(CEntityAlive& man);
    // Out of every wound it is still in.
    void PullKnifeOut(CEntityAlive& man);
    void FinishPrey(KnifePrey& prey);
    // Whoever has the blade in him already dies, another one is free.
    void LetPreyGo();

    // The share of a written cost he can afford is that of his strength by what his outfit makes of it.
    float StaminaToSpend() const;
    float CostOfOutfit();

public:
    // Over an obstacle with his hands on it, and down in a slide.
    bool IsVaulting() const { return m_act.HasHands(); }
    // His hands rest on the ground, on an edge or on a man: his eyes see them where these are.
    bool HandsBusy() const { return m_movement.Rolls() || IsVaulting(); }
    bool HandsHoldOn() const { return HandsBusy() && cam_active == eacFirstEye; }
    bool IsSliding() const { return m_act.kind == ParkourAct::Kind::Slide; }
    bool IsKilling() const { return m_act.kind == ParkourAct::Kind::Kill; }
    bool KillByKnife(const CWeaponKnife* struck_with = nullptr) override;
    // Whether the quick strike would take somebody; looked for ten times a second.
    bool MayKillByKnife();
    // He stands or runs before something the jump key would take him over or onto.
    bool HasObstacleAhead();
    bool MaySlide();
    // Somebody else places him from now on.
    void StopAct();
    bool ActAllowsCommand(int cmd) const;
    // Jump held on touchdown turns a survivable fall into a forward tumble that takes part of the impact (MODDING.md,
    // "Landing roll"). Nothing of it is saved.
    bool IsFallRolling() const { return m_movement.Rolls(); }
    bool FallRollAllowsCommand(int cmd) const;
    // debug = the fall_roll_test console command: the roll starts without a landing and the
    // log gets one line about the sound, so the tumble can be checked on a rig that cannot jump.
    bool StartFallRoll(bool debug = false);

    GaitSpeeds m_gait;
    // Metres a second: a landing begins to hurt and kills at them. What he carries comes down with him.
    Fvector2 m_crash_speeds{};
    float m_crash_load{};
    float m_crash_worn_share{};
    float WornShareOf(const ICollisionDamageInfo& blow) const;
    void RenewCrashSpeeds();
    float m_fBreath{0.2f};
    float m_landing_speed{}; // metres a second he came down with, until his hands have heard of it
    float m_fRecoilCoeff{1.0f};
    float m_fZoomInertion{};

public:
    Fvector GetMovementSpeed() { return NET_SavedAccel; };
    //////////////////////////////////////////////////////////////////////////
    // User input/output
    //////////////////////////////////////////////////////////////////////////
public:
    virtual void IR_OnMouseMove(float x, float y) override;
    virtual void IR_OnMouseWheel(float x, float y) override;

    virtual void IR_OnKeyboardPress(int dik) override;
    virtual void IR_OnKeyboardRelease(int dik) override;
    virtual void IR_OnKeyboardHold(int dik) override;

    void IR_OnControllerPress(int dik, const ControllerAxisState& state) override;
    void IR_OnControllerHold(int dik, const ControllerAxisState& state) override;
    void IR_OnControllerStick(int dik, const ControllerAxisState& state, float seconds) override;

    void IR_OnControllerAttitudeChange(Fvector change) override;

    virtual float GetLookFactor();
    // A frame with something held to the eye. The breath held for it takes strength.
    void SteadyAim();
    // What he does in this frame, for the hands of the first person.
    hud_body MovesOfHands();
    // Nothing else can be taken into them.
    [[nodiscard]] bool AreHandsBusy() const override;

    // Whether the body takes the player's word for it now.
    bool Heeds(EGameActions action);
    // One of the things whose kind lies in the slot, counted from 0. False: there is none.
    bool UseQuickSlot(size_t slot);

private:
    void PressAction(EGameActions action, float depth);
    void HoldAction(EGameActions action, float depth);
    // A stick of the gamepad; false for any other action.
    bool HoldStick(EGameActions action, const ControllerAxisState& stick);
    // Whether the look stick turns the view: a tumbling player looks around all the same.
    [[nodiscard]] bool LooksAround();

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

    BlastRumble m_blast_rumble;
    Adrenaline m_adrenaline;
    bool m_kicks{};

private:
    CHandsMount<CActor> m_hands{*this};

public:
    virtual void g_WeaponBones(int& L, int& R1, int& R2) override;
    combat::IWeaponMount* weapon_mount() override { return &m_hands; }
    combat::Line line_of_fire(const Fvector& reach);
    bool may_fire() const;
    virtual BOOL g_State(SEntityState& state) const override;
    virtual float GetWeaponAccuracy() const override;
    bool IsZoomAimingMode() const override { return m_bZoomAimingMode; }
    virtual float MaxCarryWeight() const override;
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

public:
    virtual bool net_Spawn(CSE_Abstract* DC) override;
    virtual void net_Export(NET_Packet& P) override; // export to server
    virtual void net_Destroy() override;
    // object serialization
    virtual void save(NET_Packet& output_packet) override;
    virtual void load(IReader& input_packet) override;
    virtual void net_Save(NET_Packet& P) override;
    virtual bool net_SaveRelevant() override;

protected:
    Fvector NET_SavedAccel;

    virtual bool can_validate_position_on_spawn() override { return false; }

    //////////////////////////////////////////////////////////////////////////
    // Actor physics
    //////////////////////////////////////////////////////////////////////////
public:
    void g_Physics(Fvector& accel, float jump, float dt);
    // The place the step of this frame left the body at, for the camera and for whoever looks at the player after it.
    void FollowBody();
    virtual void ForceTransform(const Fmatrix& m) override;
    void ForceTransformAndDirection(const Fmatrix& m) override;
    void MoveActor(Fvector NewPos, Fvector NewDir) override;

    virtual void SpawnAmmoForWeapon(CInventoryItem* pIItem);
    virtual void RemoveAmmoForWeapon(CInventoryItem* pIItem);
    virtual void spawn_supplies() override;
    virtual bool human_being() const override { return true; }
    shared_str GetDefaultVisualOutfit() const override { return m_DefaultVisualOutfit; }
    virtual void SetDefaultVisualOutfit(shared_str DefaultOutfit) { m_DefaultVisualOutfit = DefaultOutfit; };
    virtual void UpdateAnimation() { g_SetAnimation(MovingState()); };
    void ChangeVisual(shared_str NewVisual) override;
    virtual void OnChangeVisual() override;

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
    Sitter* m_sitter{};

    shared_str shadow_caster_visual() const;
    void bind_shadow_caster(IKinematics* body);

private: // IPhysicsShellHolder
    void HideAllWeapons(bool hide) override;
    bool ObjectHands(Fvector& at, float& reach) override;

public:
    void SetCantRunState(bool bSet);

private:
    CActorCondition* m_entity_condition;
    std::unique_ptr<HazardSense> m_hazards;
    std::unique_ptr<LessonsTold> m_lessons;
    std::unique_ptr<QuickSlots> m_quick_slots;
    std::unique_ptr<NamedBoosters> m_named_boosters;

protected:
    virtual CEntityConditionSimple* create_entity_condition(CEntityConditionSimple* ec) override;

public:
    IC CActorCondition& conditions() const;
    HazardSense& hazards() const { return *m_hazards; }
    virtual IFactoryObject* _construct() override;
    virtual bool natural_weapon() const override { return false; }
    virtual bool natural_detector() const override { return false; }
    virtual bool use_center_to_aim() const override;

public:

    virtual bool InventoryAllowSprint();
    virtual void OnNextWeaponSlot();
    void OnPrevWeaponSlot() override;
    void SwitchNightVision();
    void SwitchNightVision(bool visionOn, bool useSounds = true) override;
    void RestoreNightVision() override;
    bool GetNightVisionStatus() const override;
    void SwitchTorch();
    // A script lets the body play its kick.
    void SetKicks(bool kicks) { m_kicks = kicks; }
    [[nodiscard]] bool Kicks() const { return m_kicks; }

public:
    virtual void on_weapon_shot_start(CWeapon* weapon) override;
    virtual void on_weapon_shot_update() override;
    virtual void on_weapon_shot_stop() override;
    virtual void on_weapon_shot_remove(CWeapon* weapon) override;
    virtual void on_weapon_hide(CWeapon* weapon) override;
    Fvector weapon_recoil_delta_angle();
    Fvector weapon_recoil_last_delta();

protected:
    virtual void update_camera(CCameraShotEffector* effector);
    // step manager
    virtual bool is_on_ground() override;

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
    virtual CVisualMemoryManager* visual_memory() const override;

    virtual bool BonePassBullet(int boneID) override;
    virtual void On_B_NotCurrentEntity() override;

private:
    CLocationManager* m_location_manager;

public:
    const CLocationManager& locations() const override
    {
        VERIFY(m_location_manager);
        return (*m_location_manager);
    }

private:
    ALife::_OBJECT_ID m_saved_vehicle;

public:
    virtual bool register_schedule() const override { return false; }
    virtual bool is_ai_obstacle() const override;

    float GetRestoreSpeed(ALife::EConditionRestoreType const& type);

public:
    virtual void On_SetEntity() override;
    virtual void On_LostEntity() override{};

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

extern CActor* g_actor;
CActor* Actor();
