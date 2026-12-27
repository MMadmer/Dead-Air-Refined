#pragma once

#include "creature/ai/monsters/control_combase.h"
#include "creature/ai/monsters/ai_monster_defs.h"
#include "creature/ai/monsters/beast_gait.h"
#include "creature/ai/monsters/body_bend.h"
#include "creature/ai/monsters/motion_set.h"
#include "xrCommon/xr_deque.h"
#include "creature/ai/monsters/control_com_defs.h"

#include <optional>

class IRenderVisual;

struct SEventVelocityBounce : public ControlCom::IEventData
{
    float m_ratio;

    SEventVelocityBounce(const float ratio) : m_ratio(ratio) {}
};

//////////////////////////////////////////////////////////////////////////
class CControlAnimationBase : public CControl_ComBase
{
    using inherited = CControl_ComBase;

protected:
    // информация о текущей анимации
    SCurrentAnimationInfo m_cur_anim;

    // -------------------------------------------------------------------------------------
    // Acceleration
    struct
    {
        bool active;
        bool enable_braking; // не использовать при торможении

        EAccelType type;

        float calm;
        float aggressive;
    } m_accel;

    // What the model has of the motions of its creature.
    const MotionSet* m_set{};
    xr_vector<SAnimItem*> m_anim_storage;

public:
    EAction m_tAction;

protected:
    EMotionAnim spec_anim;
    EMotionAnim prev_motion;

    EMotionAnim m_override_animation; // used if != eAnimUndefined
    u32 m_override_animation_index; // used if != -1

    // -------------------------------------------------------------------------
    u32 spec_params; // дополнительные параметры
    TTime fx_time_last_play;
    float m_prev_character_velocity;

    bool m_state_attack;
    bool braking_mode;
    // ---------------------------------------------------------------------------------------

    xr_vector<SAAParam> m_attack_anims; // работа с анимациями атаки

    // The body as it really goes and turns.
    struct Body
    {
        Fvector place{};
        float yaw{};
        bool known{}; // there was a frame before this one
        bool on_ground{};
        Fvector velocity{}; // over what bears it, metres a second
        float spin{}; // radians a second, to the right
    } m_body;

    // What the body goes by. What is shown may be another: who is held on his way stands, who turns back turns first.
    EMotionAnim m_asked{eAnimStandIdle};
    float m_held{}; // seconds a gait has been asked for and the body has not moved
    bool m_held_back{};
    bool m_turns_first{};
    float m_turns_for{}; // seconds, until it goes
    bool m_turns_running{}; // the motion of a turn at a run turns indeed, and does not only look aside

    static constexpr float hard_braking = 8.f; // metres a second squared: of any beast
    static constexpr u32 every_strike = u32(-1);
    u32 m_strikes{every_strike}; // the variants of the attack that reach the enemy where he is
    float m_strike_waits{}; // seconds it has stood without a turn to where a strike reaches him
    bool m_strike_over{};

    // The model whose motions are known, and which of those that stop at their end can go round.
    IRenderVisual* m_visual{};
    IKinematicsAnimated* m_model{};
    bool m_gaits_asked{};
    struct Round
    {
        MotionID motion;
        bool goes{};
        gait::Gait loop; // its gait as that of one
    };
    xr_deque<Round> m_rounds; // they stay where they are
    BlendRef m_round; // the motion that goes round now
    float m_round_moment{}; // of it in the last frame

    BodyBend m_bend;

protected:
    void init_anim_storage();
    void free_anim_storage();

    [[nodiscard]] EMotionAnim motion_of(EAction action) const;
    [[nodiscard]] bool replaces(MotionSet::When when) const;

public:
    [[nodiscard]] bool has(EMotionAnim motion) const { return motion < eAnimCount && m_anim_storage[motion]; }

    CControlAnimationBase();
    virtual ~CControlAnimationBase();

    // Control_ComBase interface
    virtual void reinit();
    virtual void on_event(ControlCom::EEventType, ControlCom::IEventData*);
    virtual void on_start_control(ControlCom::EControlType type);
    virtual void on_stop_control(ControlCom::EControlType type);
    virtual void update_frame();

    void ScheduledInit();

    // создание карты анимаций (выполнять на Monster::Load)
    ICF bool AddAnim(const EMotionAnim ma, cpcstr tn, const int s_id, SVelocityParam* vel, const EPState p_s, const bool required = true)
    {
        return AddAnim(ma, tn, s_id, vel, p_s, {}, required);
    }

    bool AddAnim(EMotionAnim ma, pcstr tn, int s_id, SVelocityParam* vel, EPState p_s, const SAnimItem::Effects& fxs, bool required = true);

    // The motions of the creature of this section, once its speeds are read. The set outlives it.
    void take(const MotionSet& set, pcstr section, bool effects = true);
    // The name of what the model plays in this place, without its number; empty: it has nothing.
    [[nodiscard]] pcstr prefix(EMotionAnim motion) const;

    // -------------------------------------
    bool CheckTransition(EMotionAnim from, EMotionAnim to);

    void SetSpecParams(u32 param) { spec_params |= param; }
    void SetCurAnim(EMotionAnim a);

    EMotionAnim GetCurAnim() const { return cur_anim_info().get_motion(); }
    // работа с анимациями атак
    void AA_reload(LPCSTR section);
    SAAParam& AA_GetParams(LPCSTR anim_name);
    SAAParam& AA_GetParams(MotionID motion, float time_perc);

    // FX's
    void FX_Play(EHitSide side, float amount);

    MotionID get_motion_id(EMotionAnim a, u32 index = u32(-1)) const;

protected:
    void UpdateAnimCount();

    // работа с анимациями атак
    void AA_Clear();
    void AA_SwitchAnimation(EMotionAnim a, u32 i3);

    // дополнительные функции
    EPState GetState(EMotionAnim a);
    void CheckReplacedAnim();

    CMotionDef* get_motion_def(SAnimItem* it, u32 index) const;

public:
    float GetAnimSpeed(EMotionAnim anim);
    bool IsStandCurAnim();
    // The true velocity of the body over the ground, metres a second in the world.
    Fvector body_velocity() const { return m_body.velocity; }
    //////////////////////////////////////////////////////////////////////////
protected:
    void update();

protected:
    void SelectAnimation();
    void SelectVelocities();

    [[nodiscard]] bool goes_its_way() const;
    [[nodiscard]] u32 way_gait() const;
    EAction VelocityIndex2Action(u32 velocity_index);

    void stop_now();

    // The gaits (control_animation_base_gait.cpp).
    void take_model();
    void measure_body(float seconds);
    [[nodiscard]] MotionID first_motion(EMotionAnim place) const;
    [[nodiscard]] const gait::Gait* gait_of(MotionID motion) const;
    [[nodiscard]] const gait::Gait* round_of(MotionID motion);
    [[nodiscard]] bool strikes(MotionID motion) const;
    [[nodiscard]] std::optional<CycleStart> start_of(const BlendRef& shown, MotionID next);
    [[nodiscard]] float speed_of_clip(EMotionAnim place) const;
    [[nodiscard]] beast::Speeds speeds_of(EMotionAnim place) const;
    [[nodiscard]] bool gait_of_pair(float speed, float soon, EMotionAnim asked, EMotionAnim& fit, float& rate);
    void turn_running();
    [[nodiscard]] bool turns_first(float away);
    [[nodiscard]] float turn_to_go() const;
    [[nodiscard]] float turn_by_clip(float asked) const;
    void keep_round(float seconds);
    void bend_body(float seconds);
    [[nodiscard]] float way_aside() const;

    // The attack begins where one of its strikes reaches.
    [[nodiscard]] u32 strikes_at(float angle) const;
    [[nodiscard]] bool may_strike();

public:
    //-------------------------------------------------------------------------------
    // Acceleration

    void accel_init();
    void accel_load(pcstr section);

    void accel_activate(EAccelType type);

    void accel_deactivate()
    {
        m_accel.active = false;
        m_accel.enable_braking = false;
    }

    void accel_set_braking(bool val = true) { m_accel.enable_braking = val; }

    [[nodiscard]] float accel_get(EAccelValue val = eAV_Accel) const;

    [[nodiscard]] bool accel_active(const EAccelValue val = eAV_Accel) const
    {
        return (val == eAV_Accel) ? m_accel.active : m_accel.enable_braking;
    }

    bool accel_check_braking(float before_interval, float nominal_speed);

    // --------------------------------------------------------------------------------

    void CheckVelocityBounce();

    // Other
    void SetTurnAnimation();

public:
    [[nodiscard]]
    SCurrentAnimationInfo& cur_anim_info() { return m_cur_anim; }

    [[nodiscard]]
    const SCurrentAnimationInfo& cur_anim_info() const { return m_cur_anim; }

    void select_animation(bool anim_end = false);

    void check_hit(MotionID motion, float time_perc);

    float get_animation_length(EMotionAnim anim, u32 index) const; // anim must exist
    bool get_animation_info(EMotionAnim anim, u32 index, MotionID& motion, float& length) const;
    float get_animation_hit_time(EMotionAnim anim, u32 index) const;
    u32 get_animation_variants_count(EMotionAnim anim) const;

    // you need to call it with default arguments to turn it off
    void set_override_animation(EMotionAnim anim = eAnimUndefined, u32 index = -1);
    void set_override_animation(pcstr name);
    void clear_override_animation();
    EMotionAnim get_override_animation() const { return m_override_animation; }
    bool has_override_animation() const { return get_override_animation() != eAnimUndefined; }
};
