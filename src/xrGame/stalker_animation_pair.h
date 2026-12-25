////////////////////////////////////////////////////////////////////////////
//	Module 		: stalker_animation_pair.h
//	Created 	: 25.02.2003
//  Modified 	: 19.11.2004
//	Author		: Dmitriy Iassenev
//	Description : Stalker animation pair
////////////////////////////////////////////////////////////////////////////

#pragma once

#include "Include/xrRender/Kinematics.h"
#include "ai/ai_monsters_anims.h"
#include "xrEngine/Feel_Touch.h"

class CAI_Stalker;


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

public:
    bool m_just_started;

#ifdef DEBUG
private:
    LPCSTR m_object_name;
    LPCSTR m_animation_type_name;
#endif // DEBUG

private:
    void select_animation(const ANIM_VECTOR& array, const ANIMATION_WEIGHTS* weights);
    void play_global_animation(IKinematicsAnimated* skeleton_animated, PlayCallback callback, const u32& bone_part,
        const bool& use_animation_movement_control, const bool& local_animation, bool mix_animations);

public:
    IC CStalkerAnimationPair(CAI_Stalker* object);
    void reset();
    void synchronize(IKinematicsAnimated* skeleton_animated, const CStalkerAnimationPair& stalker_animation_pair) const;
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
        const bool& local_animation, bool continue_interrupted_animation = true, const u32& bone_part = all_bone_parts,
        bool mix_animations = true);

#ifdef DEBUG
public:
    IC void set_dbg_info(LPCSTR object_name, LPCSTR animation_type_name);
    BLEND_ID* blend_id(IKinematicsAnimated* skeleton_animated, BLEND_ID& result) const;
#endif // DEBUG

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

#include "stalker_animation_pair_inline.h"
