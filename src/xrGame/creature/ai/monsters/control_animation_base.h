#pragma once

#include "creature/ai/monsters/control_combase.h"
#include "creature/ai/monsters/ai_monster_defs.h"
#include "creature/ai/monsters/motion_set.h"
#include "xrCDB/xr_collide_defs.h"
#include "creature/ai/monsters/control_com_defs.h"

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
    bool IsTurningCurAnim();
    void ValidateAnimation();

    //////////////////////////////////////////////////////////////////////////
protected:
    void update();

protected:
    void SelectAnimation();
    void SelectVelocities();

    EAction GetActionFromPath();
    EAction VelocityIndex2Action(u32 velocity_index);

    void stop_now();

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

    bool accel_chain_get(float cur_speed, EMotionAnim target_anim, EMotionAnim& new_anim, float& a_speed);
#ifdef DEBUG
    void accel_chain_test() const;
#endif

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
    void set_animation_speed();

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

private:
    collide::rq_results m_hit_query_results;
};
