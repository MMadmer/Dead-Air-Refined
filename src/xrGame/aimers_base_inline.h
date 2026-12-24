////////////////////////////////////////////////////////////////////////////
//	Module 		: aimers_base_inline.h
//	Created 	: 04.04.2008
//  Modified 	: 08.04.2008
//	Author		: Dmitriy Iassenev
//	Description : aimers base class inline functions
////////////////////////////////////////////////////////////////////////////

#ifndef AIMERS_BASE_INLINE_H_INCLUDED
#define AIMERS_BASE_INLINE_H_INCLUDED

template <u32 bone_count0, u32 bone_count1>
inline void aimers::base::fill_bones(u32 const (&bones)[bone_count0], u16 const (&bones_ids)[bone_count1],
    Fmatrix (&local_bones)[bone_count1], Fmatrix (&global_bones)[bone_count1])
{
    static_assert(bone_count0 <= bone_count1, "Invalid arrays passed.");

    // Either as the body stands by its motions now, or as the animation will leave it.
    Fmatrix left_at[BoneSet::capacity];
    if (m_animation_start)
        m_animated.UpdateTracks();
    else
    {
        const float end = float(m_animated.LL_MotionFrames(m_animation_id)) * SAMPLE_SPF - (SAMPLE_SPF + EPS);
        m_animated.LL_MotionPose(m_animation_id, end, left_at, BI_NONE, m_layers);
    }

    {
        u32 const* i = bones;
        u32 const* e = bones + bone_count0;
        for (; i != e; ++i)
        {
            VERIFY(*i < bone_count1);
            if (m_animation_start)
                m_kinematics.Bone_GetAnimPos(local_bones[*i], bones_ids[*i], 1 << 0, true, m_layers);
            else
                local_bones[*i] = left_at[bones_ids[*i]];

            VERIFY(_valid(local_bones[*i]));
            VERIFY(_valid(m_start_transform));
            global_bones[*i].mul_43(m_start_transform, local_bones[*i]);
            VERIFY(_valid(global_bones[*i]));
        }
    }
}

#endif // #ifndef AIMERS_BASE_INLINE_H_INCLUDED
