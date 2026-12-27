#pragma once

#include "base/actor_defs.h"
#include "object/IPlayer.h"

class CActor;
struct GameEvent;

class CSE_Abstract;
class CPhysicItem;
class NET_Packet;
class CInventoryItem;
class CMotionDef;
enum class hud_takeover : u8;

#include "item/InHands.h"
#include "base/inventory_space.h"
#include "object/HudSound.h"
#include "base/combat/InputBuffer.h"
#include "base/combat/StateTimeline.h"

struct attachable_hud_item;
class CUIHudUI;
class CUIWindow;

class CHUDState
{
public:
    enum EHudStates
    {
        eIdle = 0,
        eShowing,
        eHiding,
        eHidden,
        eBore,
        eLastBaseState = eBore,
    };

    // Dead Air scripts and saves rely on the original numeric state layout.
    static_assert(eIdle == 0 && eShowing == 1 && eHiding == 2 && eHidden == 3 && eBore == 4);

private:
    u32 m_hud_item_state;
    u32 m_nextState;
    u32 m_dw_curr_state_time;

protected:
    u32 m_dw_curr_substate_time;

public:
    CHUDState()
    {
        SetState(eHidden);
        SetNextState(eHidden);
    }
    IC u32 GetNextState() const { return m_nextState; }
    IC u32 GetState() const { return m_hud_item_state; }
    IC void SetState(u32 v)
    {
        m_hud_item_state = v;
        m_dw_curr_state_time = Device.dwTimeGlobal;
        ResetSubStateTime();
    }
    IC void SetNextState(u32 v) { m_nextState = v; }
    IC u32 CurrStateTime() const { return Device.dwTimeGlobal - m_dw_curr_state_time; }
    IC void ResetSubStateTime() { m_dw_curr_substate_time = Device.dwTimeGlobal; }
    virtual void SwitchState(u32 S) = 0;
    virtual void OnStateSwitch(u32 S, u32 oldState) = 0;
};

class CHudItem : public CHUDState, public InHands
{
protected:
    CHudItem();
    virtual ~CHudItem();
    virtual IFactoryObject* _construct();

    Flags16 m_huditem_flags;
    enum
    {
        fl_pending = (1 << 0),
        fl_inertion_enable = (1 << 2),
        fl_inertion_allow = (1 << 3),
    };

    // Motion data
    const CMotionDef* m_current_motion_def;
    shared_str m_current_motion;
    // Of the state its motion ends; it does not run while a cycle plays.
    combat::StateTimeline m_timeline;
    u32 m_startedMotionState;
    u8 m_started_rnd_anim_idx;
    // A movement change is picking the idle cycle again: the cycle already playing is kept.
    bool m_movement_reselect{};
    // Sprint transitions, for content that has them: anm_idle_sprint_start / anm_idle_sprint_end
    // followed by the suffix of the sprint cycle (anm_idle_sprint_w_gl -> anm_idle_sprint_start_w_gl).
    // The sprint has begun for this item (with that suffix); the stop-at-end clip running is one.
    bool m_sprint_latched{};
    bool m_transition_running{};
    xr_string m_sprint_suffix;
    shared_str SprintTransition(const shared_str& motion);

public:
    virtual void Load(LPCSTR section);
    virtual bool net_Spawn(CSE_Abstract* DC) { return true; };
    virtual void net_Destroy(){};
    virtual void OnEvent(const GameEvent& event);

    virtual void OnH_A_Chield();
    virtual void OnH_B_Chield();
    virtual void OnH_B_Independent(bool just_before_destroy);
    virtual void OnH_A_Independent();

    virtual void PlaySound(LPCSTR alias, const Fvector& position);
    virtual void PlaySound(pcstr alias, const Fvector& position, u8 index); //Alundaio: Play at index
    // A busy item keeps the press for a moment.
    virtual bool Action(u16 cmd, u32 flags);
    void OnMovementChanged(ACTOR_DEFS::EMoveCommand cmd) override;
    void RestHands(bool cut_clip) override;
    IPlayer* HoldingActor() const override;
    IRenderable& DrawnAs(IRenderable& hands) override;

    virtual void TransformPosFromWorldToHud(Fvector& worldPos);
    virtual void TransformDirFromWorldToHud(Fvector& worldDir);

    BOOL GetHUDmode();
    IC BOOL IsPending() const { return !!m_huditem_flags.test(fl_pending); }
    virtual bool ActivateItem();
    virtual void DeactivateItem();
    virtual void SendDeactivateItem();
    virtual void OnActiveItem(){};
    virtual void OnHiddenItem(){};
    virtual void SendHiddenItem(); // same as OnHiddenItem but for client... (sends message to a server)...
    virtual void OnMoveToRuck(const SInvItemPlace& prev);

    u32 StateLeft() const { return m_timeline.left(); } // ms until the state is over
    bool IsHidden() const { return GetState() == eHidden; } // Does weapon is in hidden state
    bool IsHiding() const { return GetState() == eHiding; }
    bool IsShowing() const { return GetState() == eShowing; }
    virtual void SwitchState(u32 S) override;
    virtual void OnStateSwitch(u32 S, u32 oldState) override;

    virtual void OnAnimationEnd(u32 state);
    // What the state is for happens now: the rounds are in, the blade strikes. Once in every motion that stops at its
    // end, before that end, unless its marks name the moment more than once.
    virtual void OnStateAct(u32 state) {}
    // Every mark of a motion of this state is its act, whatever the name of the mark.
    virtual bool EveryMarkActs(u32 state) const { return false; }
    // The state is over now; what was to happen in it happens, but for an act that takes the whole motion.
    void FinishState();
    // Cut short, the state does not do what it is for: a magazine that is still in the hand loads no gun.
    virtual bool ActTakesWholeMotion(u32 /*state*/) const { return false; }
    // The motion of the state is there at once, whatever the hands were in.
    virtual bool StateSnapsIn(u32 /*state*/) const { return false; }
    // A state that goes on until something else ends it (idle, a gun's fire held by the trigger).
    // Every other one ends with its cycle, or after a moment when its cycle is not in the hands.
    virtual bool StateOutlivesMotion(u32 state) const { return state == eIdle; }
    // The hud section names this cycle, but the hands model does not carry it (in sight or not).
    bool HudCycleMissing(const shared_str& anim_name) const;

    virtual void PlayAnimIdle();
    virtual void PlayAnimBore();
    bool TryPlayAnimIdle();
    virtual bool MovingAnimAllowedNow() { return true; }
    // The idle of a walk in the item's present condition; without it the hands keep the ordinary idle.
    virtual shared_str MovingClip(bool crouched) const;
    virtual void PlayAnimIdleSprint();

    virtual void UpdateCL();
    // Its own model is seen in the world, not only in the first person's hands.
    bool ShownInWorld() const;

    virtual void UpdateXForm() = 0;

    u32 PlayHUDMotion(const shared_str& M, BOOL bMixIn, CHudItem* W, u32 state);
    u32 PlayHUDMotion(const shared_str& M, const shared_str& M2, BOOL bMixIn, CHudItem* W, u32 state);
    u32 PlayHUDMotion_noCB(const shared_str& M, BOOL bMixIn, hud_takeover takeover);
    void StopCurrentAnimWithoutCallback();

protected:
    // The item acts on this command now. The press of fire, aim or reload that it does not act on is kept for a moment
    // and given again.
    virtual bool Listens(u16 cmd) const { return !IsPending(); }
    // The command means something when its key is let go of before the item listens.
    virtual bool TapCounts(u16 cmd) const { return true; }

private:
    u32 SaidLength(const shared_str& motion) const;
    void MarkTimeline();
    void UpdateTimeline();
    void Act();
    void EndMotion();
    bool CutByPlayer() const;
    void GiveKeptPress();

    combat::InputBuffer m_input;

public:
    attachable_hud_item* HudItemData() const;
    void on_a_hud_attach() override;
    void on_b_hud_detach() override;
    bool HudInertion() const override { return m_huditem_flags.test(fl_inertion_enable) && m_huditem_flags.test(fl_inertion_allow); }
    void render_item_3d_ui() override;
    bool render_item_3d_ui_query() override;
    virtual bool CheckCompatibility(CHudItem*) { return true; }
    CUIWindow* Get3dUI() const;
    void Reset3dUI();
protected:
    IC void SetPending(BOOL H) { m_huditem_flags.set(fl_pending, H); }
    shared_str hud_sect;

    //кадры момента пересчета XFORM и FirePos
    u32 dwFP_Frame;
    u32 dwXF_Frame;

    IC void EnableHudInertion(BOOL B) { m_huditem_flags.set(fl_inertion_enable, B); }
    IC void AllowHudInertion(BOOL B) { m_huditem_flags.set(fl_inertion_allow, B); }
    u32 m_animation_slot;

    HUD_SOUND_COLLECTION m_sounds;
    shared_str m_hud_ui_tag;
    CUIHudUI* m_hud_ui{};

private:
    CPhysicItem* m_object;
    CInventoryItem* m_item;

public:
    const shared_str& HudSection() const override { return hud_sect; }
    IC CPhysicItem& object() const
    {
        VERIFY(m_object);
        return (*m_object);
    }
    IC CInventoryItem& item() const
    {
        VERIFY(m_item);
        return (*m_item);
    }
    IC u32 animation_slot() { return m_animation_slot; }

    CHudItem* cast_hud_item() override { return this; }
    bool isHUDAnimationExist(pcstr anim_name, bool silent = false) const;
    pcstr WhichHUDAnimationExist(pcstr anim_name, pcstr anim_name2, bool silent = false) const;
};
