////////////////////////////////////////////////////////////////////////////
//	Module 		: stalker_animation_manager.h
//	Created 	: 25.02.2003
//  Modified 	: 19.11.2004
//	Author		: Dmitriy Iassenev
//	Description : Stalker animation manager
////////////////////////////////////////////////////////////////////////////

#pragma once

#include "creature/stalker_animation_pair.h"
#include "xrCore/Animation/PoseLayers.h"
#include "creature/stalker_animation_gait.h"
#include "creature/stalker_animation_script.h"
#include "creature/stalker_matcher.h"
#include "base/ai_monster_space.h"
#include "xrAICore/Navigation/graph_engine_space.h"
#include "xrCommon/xr_deque.h"

class CAniVector;

class CMotionDef;
class CBlend;
class CAI_Stalker;
class CWeapon;
class CMissile;
class CPropertyStorage;
class CStalkerAnimationData;
struct CycleStart;

class CStalkerAnimationManager final
{
public:
    using SCRIPT_ANIMATIONS = xr_deque<CStalkerAnimationScript>;
    using EMovementDirection = MonsterSpace::EMovementDirection;
    using EBodyState = MonsterSpace::EBodyState;
    using _value_type = GraphEngineSpace::_solver_value_type;
    using _condition_type = GraphEngineSpace::_solver_condition_type;
    using BLEND_ID = CStalkerAnimationPair::BLEND_ID;
    using ANIMATION_ID = BLEND_ID;

private:
    const CStalkerAnimationData* m_data_storage{};
    SCRIPT_ANIMATIONS m_script_animations;

private:
    CStalkerAnimationPair m_global;
    CStalkerAnimationPair m_head;
    CStalkerAnimationPair m_torso;
    CStalkerAnimationPair m_legs;
    CStalkerAnimationPair m_script;

private:
    // Where his body is turned against his way, and which way he goes by as it is turned now.
    u32 m_direction_since{};
    EMovementDirection m_current_direction;
    EMovementDirection m_previous_speed_direction{};
    u32 m_change_direction_time;
    mutable int m_looking_back;

private:
    int m_crouch_state_config;
    int m_crouch_state;
    bool m_no_move_actual;

private:
    CAI_Stalker* m_object;
    IRenderVisual* m_visual{};
    IKinematicsAnimated* m_skeleton_animated{};

private:
    bool m_call_script_callback{ false };
    bool m_call_global_callback{ false };
    bool m_start_new_script_animation{};

private:
    u32 m_script_bone_part_mask;

private:
    float m_target_speed;
    float m_last_non_zero_speed;
    bool m_special_danger_move;

public:
    using AnimationSelector = Delegate<MotionID(bool&)>;
    using AnimationCallback = Delegate<void()>;
    using AnimationModifier = Delegate<void(CBlend*)>;

private:
    AnimationSelector m_global_selector;
    AnimationCallback m_global_callback;
    AnimationModifier m_global_modifier;

private:
    // The legs.
    StalkerMatcher m_matcher;
    StalkerMatcher::Set m_asks{}; // what clips are looked for in this frame
    StalkerMatcher::Set m_matched{}; // what the clip that plays was found for: none when the table has chosen it
    u32 m_question{}; // changes when what is asked does
    float m_asked_speed{};
    Fvector m_asked_way{};
    float m_asked_heading{};

    MotionID m_torso_steps; // the clip of the legs the clip of the torso was made with
    std::optional<u32> m_stands_on; // the foot that has come down last
    bool m_gaits_known{}; // they are asked for
    bool m_limps{};

    // How he turns on the spot.
    u32 m_stood_at{u32(-1)}; // the last frame he stood in
    footwork::Side m_turn{};
    float m_turn_speed{};
    bool m_follows_aim{};

private:
    // How the sight turns the spine, the shoulders and the head.
    poses::LayerId m_bone_turns[3]{};
    poses::LayerWeight m_bone_turns_weigh_by{};

private:
    IC bool strapped(CWeapon& weapon) const;

public:
    IC bool standing() const;

private:
    IC EBodyState body_state() const;

private:
    bool need_look_back() const;
    // In the hands and pointed: the chest is turned by the aim.
    bool weapon_at_shoulder() const;

private:
    MotionID aim_animation(const u32& slot, const xr_vector<CAniVector>& animation, const u32& index) const;
    MotionID no_object_animation(const EBodyState& body_state) const;
    MotionID unknown_object_animation(u32 slot, const EBodyState& body_state) const;
    MotionID weapon_animation(CWeapon& weapon, const EBodyState& body_state);
    MotionID missile_animation(CMissile& missile, const EBodyState& body_state);

private:
    void choose_direction(float yaw);
    void choose_speed_direction(float yaw);
    MotionID legs_move_animation();
    MotionID legs_no_move_animation();

    bool stands() const;
    float left_to_turn() const;
    void remember_foot();
    float nearest_moment(MotionID motion, const footwork::Span& span) const;
    CycleStart legs_start(MotionID motion);
    // Badly hurt and calm he walks by the clips made for it.
    MotionID hurt_animation() const;
    void feel_wounds();

    StalkerMatcher::Set wanted_set() const;
    void ask_match(StalkerMatcher::Set set);
    void keep_pace(float seconds);
    void lead_torso();
    void pace_reload();
    // Something else has the whole body.
    void leave_legs();
    void follow_aim();

private:
    MotionID global_critical_hit();

private:
    MotionID assign_head_animation();
    MotionID assign_torso_animation();
    MotionID assign_legs_animation();
    const CStalkerAnimationScript& assign_script_animation();
    void declare_bone_turns();
    void settle_bone_turns();

public:
    MotionID assign_global_animation(bool& animation_movement_controller);
    IC bool non_script_need_update() const;

private:
    IC bool script_callback() const;
    IC bool need_update() const;
    IC void update_tracks();

private:
    IC void play_script_impl();
    bool play_script();

private:
    IC void play_global_impl(const MotionID& animation, bool const& animation_movement_controller);
    bool play_global();

private:
    IC void play_head();
    IC void play_torso();
    void play_legs();
    void update_impl();

private:
    static void global_play_callback(CBlend* blend);
    static void head_play_callback(CBlend* blend);
    static void torso_play_callback(CBlend* blend);
    static void legs_play_callback(CBlend* blend);
    static void script_play_callback(CBlend* blend);

public:
    CStalkerAnimationManager(CAI_Stalker* object);
    virtual void reinit();
    virtual void reload();
    virtual void update();
    void play_delayed_callbacks();

    // The model is another one, or gone.
    bool has_model() const { return m_visual; }
    void leave_model();
    // Asks what the feet do in the clips of the table, once a model whose legs are known.
    void learn_gaits();

    // A clip was found for what was asked in this frame.
    void take_match(const StalkerMatcher::Choice& choice);
    // Turns the body of who stands as his legs do it, after the sight has said where to and before it looks there. The angle
    // it still has to come to, or nothing when he does not stand: then the sight turns him.
    std::optional<float> turn_on_the_spot(float seconds);

public:
    void add_script_animation(LPCSTR animation, bool hand_usage = false, bool use_movement_controller = false);
    void add_script_animation(
        LPCSTR animation, bool hand_usage, Fvector position, Fvector rotation, bool local_animation);
    IC void clear_script_animations();
    IC void pop_script_animation();
    IC const SCRIPT_ANIMATIONS& script_animations() const;
    IC void special_danger_move(const bool& value);

public:
    IC CStalkerAnimationPair& global();
    IC CStalkerAnimationPair& head();
    IC CStalkerAnimationPair& torso();
    IC CStalkerAnimationPair& legs();
    IC CStalkerAnimationPair& script();
    IC CAI_Stalker& object() const;
    IC const float& target_speed() const;
    IC const bool& special_danger_move() const;

public:
    IC AnimationSelector const& global_selector() const;
    IC void global_selector(AnimationSelector const& selector);
    IC AnimationCallback const& global_callback() const;
    IC void global_callback(AnimationCallback const& callback);
    IC AnimationModifier const& global_modifier() const;
    IC void global_modifier(AnimationModifier const& modifier);
    IC CStalkerAnimationData const& data_storage() const;

public:
    // After whatever turns the sight.
    void renew_bone_turns();
    void weigh_bone_turns(poses::LayerWeight weigh_by);
    poses::LayerWeight bone_turns_weigh_by() const { return m_bone_turns_weigh_by; }
};

#include "creature/stalker_animation_manager_inline.h"
