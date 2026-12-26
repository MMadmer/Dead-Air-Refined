// Copyright (c) 2026 Grizzly
// Released under the MIT licence, see License.txt
#include "stdafx.h"
#pragma hdrstop

#include "MeshPoses.h"

#include "FHierrarhyVisual.h"
#include "SkeletonAnimated.h"

namespace xray::render
{
namespace
{
constexpr float longest = 30; // seconds of a motion

void parts_of(dxRender_Visual* const visual, std::vector<dxRender_Visual*>& parts)
{
    switch (visual->Type)
    {
    case MT_HIERRARHY:
    case MT_SKELETON_ANIM:
    case MT_SKELETON_RIGID:
        for (dxRender_Visual* const child : static_cast<FHierrarhyVisual*>(visual)->children)
            parts_of(child, parts);
        return;
    default:
        if (visual->shader)
            parts.push_back(visual);
    }
}
} // namespace

MeshPoses::MeshPoses(dxRender_Visual* const whole, const std::string_view name, std::string_view motions) : m_whole(whole)
{
    parts_of(whole, m_parts);
    if (whole->Type != MT_SKELETON_ANIM && whole->Type != MT_SKELETON_RIGID)
        return;
    m_skeleton = static_cast<CKinematics*>(whole);
    if (whole->Type == MT_SKELETON_ANIM)
        m_animated = static_cast<CKinematicsAnimated*>(whole);
    while (m_animated && !motions.empty())
    {
        const size_t comma = motions.find(',');
        std::string_view one = motions.substr(0, comma);
        motions.remove_prefix(comma == motions.npos ? motions.size() : comma + 1);
        one.remove_prefix(std::min(one.find_first_not_of(' '), one.size()));
        one = one.substr(0, one.find_last_not_of(' ') + 1);
        // One it has not keeps its number: it stands still then.
        const MotionID id = m_animated->ID_Cycle_Safe(std::string(one).c_str());
        Motion& motion = m_motions.emplace_back(Motion{id, u32(m_poses.size()), 1, 1, true});
        if (id.valid())
        {
            CMotionDef* const how = m_animated->LL_GetMotionDef(id);
            const float length = std::min(float(m_animated->LL_MotionFrames(id)) * SAMPLE_SPF, longest);
            motion.count = std::max(u32(length * a_second), 1u);
            motion.speed = how->Speed();
            motion.ends = how->StopAtEnd();
        }
        else
            Msg("! [effects] the model '%s' has no motion '%s'", std::string(name).c_str(), std::string(one).c_str());
        m_poses.resize(m_poses.size() + motion.count);
    }
    if (m_motions.empty())
        stand(m_poses.emplace_back());
}

MeshPoses::~MeshPoses()
{
    IRenderVisual* visual = m_whole;
    RImplementation.model_Delete(visual, false);
}

void MeshPoses::stand(xr_vector<Fmatrix>& bones)
{
    m_skeleton->CalculateBones(TRUE);
    for (u16 bone = 0; bone < m_skeleton->LL_BoneCount(); ++bone)
        bones.push_back(m_skeleton->LL_GetTransform_R(bone));
}

u32 MeshPoses::at(const float motion, const float seconds, const u32 apart) const
{
    if (m_motions.empty())
        return 0;
    const Motion& its = m_motions[motion > 0 ? u32(std::min(motion, float(m_motions.size() - 1))) : 0];
    const float far = std::isfinite(seconds) ? seconds * its.speed * a_second : 0;
    const float count = float(its.count);
    const float gone = its.ends ? far : far - std::floor(far / count) * count;
    const u32 pose = u32(std::clamp(gone, 0.f, count - 1));
    return its.first + pose - pose % apart;
}

void MeshPoses::work_out(const Motion& motion, const u32 pose)
{
    xr_vector<Fmatrix>& bones = m_poses[pose];
    if (!motion.id.valid())
        return stand(bones);
    bones.resize(m_skeleton->LL_BoneCount());
    m_animated->LL_MotionPose(motion.id, float(pose - motion.first) / a_second, bones);
    for (u16 bone = 0; bone < bones.size(); ++bone)
        bones[bone].mulB_43(m_skeleton->LL_GetData(bone).m2b_transform);
}

const xr_vector<Fmatrix>* MeshPoses::bones(const u32 pose, u32& may)
{
    if (!m_skeleton)
        return nullptr;
    if (!m_poses[pose].empty())
        return &m_poses[pose];
    const auto motion = std::ranges::find_if(m_motions, [&](const Motion& of) { return pose - of.first < of.count; });
    for (u32 away = 1; !may && away < motion->count; ++away)
        for (const u32 other : {pose - away, pose + away})
            if (other - motion->first < motion->count && !m_poses[other].empty())
                return &m_poses[other];
    may -= may > 0;
    work_out(*motion, pose);
    return &m_poses[pose];
}
} // namespace xray::render
