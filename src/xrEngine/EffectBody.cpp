// Copyright (c) 2026 Grizzly
// Released under the MIT licence, see License.txt
#include "stdafx.h"
#include "EffectBody.h"

#include <algorithm>

void EffectBody::Take(IKinematics& model)
{
    m_model = &model;
    m_points = model.SkinPoints();
    m_bones.clear();
    for (const IKinematics::SkinPoint& point : *m_points)
        for (u32 link = 0; link < std::size(point.bones); ++link)
            if (point.weights[link] > 0)
                m_bones.push_back(point.bones[link]);
    std::ranges::sort(m_bones);
    m_bones.erase(std::ranges::unique(m_bones).begin(), m_bones.end());
    m_now.assign(model.LL_BoneCount(), Fidentity);
    m_before.clear();
    m_shown.clear();
}

void EffectBody::Follow(IKinematics& model, const Fmatrix& place, const float dt)
{
    const bool is_new = m_model != &model;
    if (is_new)
        Take(model);
    if (is_new || m_shown_stamp != model.LL_GetBonesVisibleStamp())
    {
        m_shown_stamp = model.LL_GetBonesVisibleStamp();
        m_shown.clear();
        for (u32 i = 0; i < m_points->size(); ++i)
            if (model.LL_GetBoneVisible((*m_points)[i].bones[0]))
                m_shown.push_back(i);
    }
    const bool is_first = m_before.empty();
    m_before.resize(m_now.size());
    m_now.swap(m_before);
    for (const u16 bone : m_bones)
        m_now[bone].mul_43(place, model.LL_GetTransform_R(bone));
    if (is_first)
        m_before = m_now;
    m_per_second = is_first || dt <= 0 ? 0 : 1 / dt;
}

void EffectBody::feel(const effects::Question& question) const
{
    for (u32 lane = 0; lane < question.lanes; ++lane)
    {
        Fvector position = question.holder->position, normal{0, 1, 0}, velocity = question.holder->velocity;
        if (!m_shown.empty())
        {
            const float pick = std::clamp(question.arguments[0][lane], 0.f, 1.f) * float(m_shown.size());
            const IKinematics::SkinPoint& point = (*m_points)[m_shown[std::min(u32(pick), u32(m_shown.size()) - 1)]];
            Fvector now{}, before{}, out{};
            for (u32 link = 0; link < std::size(point.bones) && point.weights[link] > 0; ++link)
            {
                const u16 bone = point.bones[link];
                Fvector its;
                m_now[bone].transform_tiny(its, point.place);
                now.mad(its, point.weights[link]);
                m_before[bone].transform_tiny(its, point.place);
                before.mad(its, point.weights[link]);
                m_now[bone].transform_dir(its, point.normal);
                out.mad(its, point.weights[link]);
            }
            position = now;
            normal = out.normalize_safe();
            velocity.sub(now, before).mul(m_per_second);
        }
        const float answers[]{position.x, position.y, position.z, normal.x, normal.y, normal.z, velocity.x, velocity.y, velocity.z};
        for (u32 i = 0; i < std::size(answers); ++i)
            if (question.answers[i])
                question.answers[i][lane] = answers[i];
    }
}
