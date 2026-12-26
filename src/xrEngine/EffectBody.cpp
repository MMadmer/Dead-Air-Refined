// Copyright (c) 2026 Grizzly
// Released under the MIT licence, see License.txt
#include "stdafx.h"
#include "EffectBody.h"

#include "Include/xrRender/Kinematics.h"
#include "xrCore/Animation/Bone.hpp"

#include <algorithm>
#include <array>
#include <cmath>

void EffectBody::Take(IKinematics& model)
{
    m_model = &model;
    m_shapes.clear();
    for (u16 bone = 0; bone < model.LL_BoneCount(); ++bone)
    {
        const SBoneShape& shape = model.LL_GetData(bone).shape;
        Shape made{.bone = bone, .frame = Fidentity};
        switch (shape.type)
        {
        case SBoneShape::stBox:
        {
            made.kind = Shape::Kind::Box;
            shape.box.xform_get(made.frame);
            made.half = shape.box.m_halfsize;
            made.area = 8 * (made.half.x * made.half.y + made.half.y * made.half.z + made.half.z * made.half.x);
            break;
        }
        case SBoneShape::stSphere:
            made.kind = Shape::Kind::Ball;
            made.frame.c = shape.sphere.P;
            made.half.set(shape.sphere.R, shape.sphere.R, shape.sphere.R);
            made.area = 4 * PI * _sqr(shape.sphere.R);
            break;
        case SBoneShape::stCylinder:
        {
            made.kind = Shape::Kind::Cylinder;
            made.frame.k = shape.cylinder.m_direction;
            made.frame.k.normalize_safe();
            Fvector::generate_orthonormal_basis(made.frame.k, made.frame.j, made.frame.i);
            made.frame.c = shape.cylinder.m_center;
            const float radius = shape.cylinder.m_radius, half = shape.cylinder.m_height * 0.5f;
            made.half.set(radius, radius, half);
            made.area = PI_MUL_2 * radius * (2 * half + radius);
            break;
        }
        default: continue;
        }
        if (made.area > 0)
            m_shapes.push_back(made);
    }
    m_until.resize(m_shapes.size());
    m_now.assign(m_shapes.size(), Fidentity);
    m_before.clear();
}

void EffectBody::Follow(IKinematics& model, const Fmatrix& place, const float dt)
{
    if (m_model != &model)
        Take(model);
    const bool is_first = m_before.empty();
    m_before.resize(m_shapes.size());
    m_now.swap(m_before);
    float area = 0;
    for (size_t i = 0; i < m_shapes.size(); ++i)
    {
        const Shape& shape = m_shapes[i];
        Fmatrix in_model;
        in_model.mul_43(model.LL_GetTransform(shape.bone), shape.frame);
        m_now[i].mul_43(place, in_model);
        area += model.LL_GetBoneVisible(shape.bone) ? shape.area : 0;
        m_until[i] = area;
    }
    if (is_first)
        m_before = m_now;
    m_per_second = is_first || dt <= 0 ? 0 : 1 / dt;
}

void EffectBody::feel(const effects::Question& question) const
{
    const float whole = m_until.empty() ? 0 : m_until.back();
    for (u32 lane = 0; lane < question.lanes; ++lane)
    {
        const auto pick = [&](const u32 which) { return std::clamp(question.arguments[which][lane], 0.f, 0.999999f); };
        Fvector position = question.holder->position, normal{0, 1, 0}, velocity = question.holder->velocity;
        if (whole > 0)
        {
            const float at = pick(0) * whole, u = pick(1), v = pick(2);
            const size_t number = std::min<size_t>(std::ranges::upper_bound(m_until, at) - m_until.begin(), m_until.size() - 1);
            const Shape& shape = m_shapes[number];
            // What is left of the first number chooses among the sides of the shape.
            float left = std::clamp((at - (number ? m_until[number - 1] : 0)) / shape.area, 0.f, 0.999999f);
            Fvector in, out;
            const auto round = [](const float turn) { return Fvector2{std::cos(turn * PI_MUL_2), std::sin(turn * PI_MUL_2)}; };
            switch (shape.kind)
            {
            case Shape::Kind::Ball:
            {
                const float height = u * 2 - 1, wide = std::sqrt(std::max(1 - height * height, 0.f));
                const Fvector2 way = round(v);
                out.set(way.x * wide, height, way.y * wide);
                in.mul(out, shape.half.x);
                break;
            }
            case Shape::Kind::Cylinder:
            {
                const float ends = shape.half.x / (shape.half.x + 2 * shape.half.z);
                const Fvector2 way = round(v);
                if (left < ends)
                {
                    const float wide = shape.half.x * std::sqrt(u);
                    out.set(0, 0, left * 2 < ends ? -1.f : 1.f);
                    in.set(way.x * wide, way.y * wide, out.z * shape.half.z);
                }
                else
                {
                    out.set(way.x, way.y, 0);
                    in.set(way.x * shape.half.x, way.y * shape.half.x, (u * 2 - 1) * shape.half.z);
                }
                break;
            }
            case Shape::Kind::Box:
            {
                const std::array<float, 3> size{shape.half.x, shape.half.y, shape.half.z};
                u32 axis = 0;
                for (left *= shape.area / 8; axis < 2; ++axis)
                {
                    const float side = size[(axis + 1) % 3] * size[(axis + 2) % 3];
                    if (left < side)
                        break;
                    left -= side;
                }
                const float side = size[(axis + 1) % 3] * size[(axis + 2) % 3];
                std::array<float, 3> place{}, way{};
                way[axis] = left * 2 < side ? -1.f : 1.f;
                place[axis] = way[axis] * size[axis];
                place[(axis + 1) % 3] = (u * 2 - 1) * size[(axis + 1) % 3];
                place[(axis + 2) % 3] = (v * 2 - 1) * size[(axis + 2) % 3];
                in.set(place[0], place[1], place[2]);
                out.set(way[0], way[1], way[2]);
                break;
            }
            }
            Fvector before;
            m_now[number].transform_tiny(position, in);
            m_before[number].transform_tiny(before, in);
            m_now[number].transform_dir(normal, out);
            velocity.sub(position, before).mul(m_per_second);
        }
        const float answers[]{position.x, position.y, position.z, normal.x, normal.y, normal.z, velocity.x, velocity.y, velocity.z};
        for (u32 i = 0; i < std::size(answers); ++i)
            if (question.answers[i])
                question.answers[i][lane] = answers[i];
    }
}
