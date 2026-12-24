// Copyright (c) 2026 Grizzly
// Released under the MIT licence, see License.txt
#include "StdAfx.h"

#include "PHElementShape.h"

#include "PHElement.h"
#include "PhysicsExternalCommon.h"

#ifdef DEBUG
#include "debug_output.h"
#endif

namespace
{
constexpr float least_half_size = 0.005f; // of a box: the thinnest a model may have

Fmatrix frame_of(const Fobb& box)
{
    Fmatrix frame;
    box.xform_get(frame);
    return frame;
}

Fmatrix frame_of(const Fsphere& ball) { return Fmatrix().translate(ball.P); }

// Its height goes along the second axis.
Fmatrix frame_of(const Fcylinder& cylinder)
{
    Fmatrix frame = Fidentity;
    frame.j = cylinder.m_direction;
    Fvector::generate_orthonormal_basis(frame.j, frame.k, frame.i);
    frame.c = cylinder.m_center;
    return frame;
}

// Half of the form's extent along an axis of its own frame.
float reach(const Fobb& box, const Fvector& axis)
{
    const Fvector& half = box.m_halfsize;
    return _abs(axis.x) * half.x + _abs(axis.y) * half.y + _abs(axis.z) * half.z;
}

float reach(const Fsphere& ball, const Fvector&) { return ball.R; }

float reach(const Fcylinder& cylinder, const Fvector& axis)
{
    return _abs(axis.y) * cylinder.m_height * 0.5f + _sqrt(axis.x * axis.x + axis.z * axis.z) * cylinder.m_radius;
}

void move_form(Fobb& box, const Fmatrix& frame) { box.transform(Fobb(box), frame); }
void move_form(Fsphere& ball, const Fmatrix& frame) { frame.transform_tiny(ball.P); }

void move_form(Fcylinder& cylinder, const Fmatrix& frame)
{
    frame.transform_tiny(cylinder.m_center);
    frame.transform_dir(cylinder.m_direction);
}
} // namespace

u16 CPHElementShape::number() const { return m_element->ShapeNumber(this); }

void CPHElementShape::move(const Fmatrix& frame)
{
    std::visit([&frame](auto& form) { move_form(form, frame); }, m_part.form);
}

float CPHElementShape::radius() const
{
    if (const Fobb* box = std::get_if<Fobb>(&m_part.form))
        return box->m_halfsize.x;
    if (const Fsphere* ball = std::get_if<Fsphere>(&m_part.form))
        return ball->R;
    return std::get<Fcylinder>(m_part.form).m_radius;
}

void CPHElementShape::get_xform(Fmatrix& form) const
{
    form.mul_43(m_element->stands_at(), std::visit([](const auto& own) { return frame_of(own); }, m_part.form));
}

void CPHElementShape::get_Extensions(const Fvector& axis, float center, float& low, float& high) const
{
    Fmatrix form;
    get_xform(form);
    const Fvector own_axis{axis.dotproduct(form.i), axis.dotproduct(form.j), axis.dotproduct(form.k)};
    const float half = std::visit([&own_axis](const auto& own) { return reach(own, own_axis); }, m_part.form);
    const float middle = form.c.dotproduct(axis) - center;
    low = middle - half;
    high = middle + half;
}

void CPHElementShape::get_Box(Fmatrix& form, Fvector& size) const
{
    get_xform(form);
    Fvector center;
    t_get_box(this, form, size, center);
    form.c = center;
}

std::optional<Solver::Part> shape_part(const SBoneShape& shape, const Fmatrix& offset)
{
    Solver::Part part;
    switch (shape.type)
    {
    case SBoneShape::stBox:
    {
        Fobb box = shape.box;
        box.m_halfsize.max({least_half_size, least_half_size, least_half_size});
        part.form = box;
        break;
    }
    case SBoneShape::stSphere: part.form = shape.sphere; break;
    case SBoneShape::stCylinder: part.form = shape.cylinder; break;
    default: return {};
    }
    std::visit([&offset](auto& form) { move_form(form, offset); }, part.form);
    return part;
}

#ifdef DEBUG
void CPHElementShape::dbg_draw(u32 color) const
{
    Fmatrix form;
    get_xform(form);
    debug_output().DBG_DrawMatrix(form, 0.02f);
    debug_output().DBG_DrawPoint(form.c, 0.001f, color_xrgb(0, 255, 255));
    if (const Fobb* box = std::get_if<Fobb>(&m_part.form))
        debug_output().DBG_DrawOBB(form, box->m_halfsize, color);
    else if (const Fsphere* ball = std::get_if<Fsphere>(&m_part.form))
        debug_output().DBG_DrawPoint(form.c, ball->R, color);
    else
    {
        const Fcylinder& cylinder = std::get<Fcylinder>(m_part.form);
        debug_output().DBG_DrawOBB(form, {cylinder.m_radius, cylinder.m_height * 0.5f, cylinder.m_radius}, color);
    }
}
#endif
