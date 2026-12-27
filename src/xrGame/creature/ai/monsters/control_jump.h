#pragma once
#include "creature/ai/monsters/control_combase.h"
#include "creature/ai/monsters/strike_judge.h"
#include "Include/xrRender/KinematicsAnimated.h"
#include "xrEngine/ObjectRef.h"
#include "xrNav/Leap.h"

#include <optional>
#include "creature/ai/monsters/control_com_defs.h"

struct SControlJumpData : public ControlCom::IComData
{
    ObjectRef<IGameObject> target_object;
    Fvector target_position;
    float force_factor;

    enum EFlags
    {
        eEnablePredictPosition = u32(1) << 0,
        ePrepareSkip = u32(1) << 1, // do not use prepare state
        ePrepareInMove = u32(1) << 2,
        eGlideOnPrepareFailed = u32(1) << 3, // if not set then cannot start jump
        eGlidePlayAnimOnce = u32(1) << 4,
        eGroundSkip = u32(1) << 5,
        eUseTargetPosition = u32(1) << 6,
        eDontUseVelocityBounce = u32(1) << 7,
        eUseAutoAim = u32(1) << 8,
    };

    flags32 flags;

    struct _prepare
    {
        MotionID motion;
    } state_prepare;

    struct _prepare_in_move
    {
        MotionID motion;
        u32 velocity_mask;
    } state_prepare_in_move;

    struct _glide
    {
        MotionID motion;
    } state_glide;

    struct _ground
    {
        MotionID motion;
        u32 velocity_mask;
    } state_ground;
};

class CControlJump : public CControl_ComCustom<SControlJumpData>
{
    using inherited = CControl_ComCustom<SControlJumpData>;

    enum EStateAnimJump
    {
        eStatePrepare,
        eStatePrepareInMove,
        eStateGlide,
        eStateGround,
        eStateNone
    };

    // loadable parameters
    u32 m_delay_after_jump;
    float m_jump_factor;
    float m_trace_ground_range;
    float m_hit_trace_range;
    float m_build_line_distance;
    float m_min_distance;
    float m_max_distance;
    float m_max_angle;
    float m_max_height;
    float m_auto_aim_factor;
    Fvector m_jump_start_pos;

    // run-time params
    u32 m_time_next_allowed;
    u32 m_time_started; // time jump started
    float m_jump_time; // physical-counted time of jump
    float m_blend_speed; // current anim blend speed
    Fvector m_target_position; // save target position for internal needs

    // state flags
    bool m_object_hitted;
    FlyingFront m_front;
    float m_nearest{flt_max}; // m, how near its front has come to the target of this leap
    bool m_velocity_bounced;

    // animation
    EStateAnimJump m_anim_state_prev;
    EStateAnimJump m_anim_state_current;

    u32 m_last_time_added_impulse;

public:
    virtual void load(LPCSTR section);
    virtual void reinit();
    virtual bool check_start_conditions();
    virtual void activate();
    virtual void on_release();
    virtual void on_event(ControlCom::EEventType, ControlCom::IEventData*);

    float relative_time();
    bool in_auto_aim();
    float get_auto_aim_factor() const { return m_auto_aim_factor; }
    Fvector get_jump_start_pos() const { return m_jump_start_pos; }
    // process jump
    virtual void update_frame();

    // check for distance and angle difference
    virtual bool can_jump(IGameObject* target);

    bool can_jump(Fvector const& target, bool const aggressive_jump);
    bool jump_intersect_geometry(Fvector const& target, IGameObject* ignored_object);

    // stop/break jump and all of jumping states
    virtual void stop();

    float get_max_distance() const { return m_max_distance; }
    float get_min_distance() const { return m_min_distance; }
    SControlJumpData& setup_data() { return m_data; }
    // The motion of its flight is the one that plays.
    [[nodiscard]] bool flies() const { return is_active() && m_anim_state_prev == eStateGlide; }

private:
    // In its own time; nothing when the body cannot leap there.
    std::optional<Nav::Leap> leap_to(Fvector const& target, bool check_force_factor);
    // service routines
    // build path after jump
    void grounding();
    // get target position according to object center point
    Fvector get_target(IGameObject* obj);
    // It hurts whom its front meets while the body is in the air, once.
    void hit_test();
    // The flight is over: a leap that has met nobody is a miss, and hurts nobody any more.
    void end_flight();
    void judged(bool hits);

    // check current jump state
    bool is_on_the_ground();

    // position prediction
    Fvector predict_position(IGameObject* obj, const Fvector& pos);

    void start_jump(const Fvector& point);

    // animation control method
    void select_next_anim_state();

    IC bool is_flag(SControlJumpData::EFlags flag);
};

IC bool CControlJump::is_flag(SControlJumpData::EFlags flag) { return (m_data.flags.is(flag) == TRUE); }
