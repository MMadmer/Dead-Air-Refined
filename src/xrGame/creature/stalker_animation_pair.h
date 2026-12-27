////////////////////////////////////////////////////////////////////////////
//	Module 		: stalker_animation_pair.h
//	Created 	: 25.02.2003
//  Modified 	: 19.11.2004
//	Author		: Dmitriy Iassenev
//	Description : Stalker animation pair
////////////////////////////////////////////////////////////////////////////

#pragma once

#include "Include/xrRender/Kinematics.h"
#include "creature/ai/ai_monsters_anims.h"

class CAI_Stalker;
struct CycleStart;

class CStalkerAnimationPair
{
public:
    enum
    {
        all_bone_parts = u16(0xf),
    };

public:
    using ANIMATION_WEIGHTS = xr_vector<float>;
    using BLEND_ID = std::pair<LPCSTR, LPCSTR>;

public:
    using CALLBACK_ID = Delegate<void()>;
    using CALLBACKS = xr_vector<CALLBACK_ID>;

private:
    MotionID m_animation;
    BlendRef m_blend;
    bool m_actual;
    bool m_step_dependence;
    bool m_global_animation;
    const ANIM_VECTOR* m_array;
    MotionID m_array_animation;
    CALLBACKS m_callbacks;
    Fmatrix* m_target_matrix;
    Fmatrix m_target_matrix_impl;
    bool m_callback_on_collision;
    CAI_Stalker* m_object;

private:
    void select_animation(const ANIM_VECTOR& array, const ANIMATION_WEIGHTS* weights);
    void leave_array();
    void on_play(const u32& bone_part);
    void play_global_animation(IKinematicsAnimated* skeleton_animated, PlayCallback callback, const u32& bone_part,
        const bool& use_animation_movement_control, const bool& local_animation, bool mix_animations);

public:
    IC CStalkerAnimationPair(CAI_Stalker* object);
    void reset();
    MotionID select(const ANIM_VECTOR& array, const ANIMATION_WEIGHTS* weights = 0);
    IC bool actual() const;
    IC bool animation(const MotionID& animation);
    IC const MotionID& animation() const;
    IC const BlendRef& blend() const;
    IC void step_dependence(bool value);
    IC bool step_dependence() const;
    IC void global_animation(bool global_animation);
    IC bool global_animation() const;
    IC void make_inactual();

public:
    void play(IKinematicsAnimated* skeleton_animated, PlayCallback callback, const bool& use_animation_movement_control,
        const bool& local_animation, const u32& bone_part = all_bone_parts, bool mix_animations = true);
    // On one part of the model, from a moment of the motion. BI_NONE: on the part its file names.
    void play(IKinematicsAnimated* skeleton_animated, PlayCallback callback, u16 partition, const CycleStart& start);

public:
    IC const CALLBACK_ID* callback(const CALLBACK_ID& callback) const;
    IC void add_callback(const CALLBACK_ID& callback);
    IC void remove_callback(const CALLBACK_ID& callback);
    void on_animation_end();
    IC bool need_update() const;
    IC void callback_on_collision(bool const& value);
    IC bool callback_on_collision() const;
    IC void target_matrix();
    IC void target_matrix(Fmatrix const& matrix);
    void target_matrix(Fvector const& position, Fvector const& direction);
    bool use_animation_movement_control(IKinematicsAnimated* skeleton_animated, MotionID const& motion_id) const;
};

#include "creature/stalker_animation_pair_inline.h"
