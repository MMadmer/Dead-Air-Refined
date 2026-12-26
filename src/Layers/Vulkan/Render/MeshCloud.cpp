// Copyright (c) 2026 Grizzly
// Released under the MIT licence, see License.txt
#include "stdafx.h"
#pragma hdrstop

#include "MeshCloud.h"
#include "FSkinned.h"
#include "FVisual.h"
#include "SkinVertex.h"

namespace xray::render
{
namespace
{
// What a part of a model draws with a share of its detail.
VisualDraw window_of(dxRender_Visual& part, const float detail)
{
    const auto whole = [](const Fvisual& of) { return VisualDraw{of.rm_geom._get(), of.vBase, of.vCount, of.iBase, of.dwPrimitives}; };
    const auto one = [&](const FProgressive& of) {
        const FSlideWindowItem& all = of.windows();
        const FSlideWindow& window = all.sw[u32((1 - std::clamp(detail, 0.f, 1.f)) * float(all.count - 1) + 0.5f)];
        return VisualDraw{of.rm_geom._get(), of.vBase, window.num_verts, of.iBase + window.offset, window.num_tris};
    };
    switch (part.Type)
    {
    case MT_NORMAL: return whole(static_cast<Fvisual&>(part));
    case MT_PROGRESSIVE: return one(static_cast<FProgressive&>(part));
    case MT_SKELETON_GEOMDEF_ST: return whole(static_cast<CSkeletonX_ST&>(part));
    case MT_SKELETON_GEOMDEF_PM: return one(static_cast<CSkeletonX_PM&>(part));
    default: return {};
    }
}
} // namespace

bool MeshCloud::show(dxRender_Visual& part, const float detail, const xr_vector<Fmatrix>* const bones, const u32 pose)
{
    m_part = &part;
    shader = part.shader;
    m_draw = window_of(part, detail);
    m_skin = {};
    m_about.identity();
    const CSkeletonX* const skin = skeleton_part(&part);
    if (!m_draw.geometry || !skin)
        return m_draw.geometry != nullptr;
    if (skin->rigid())
    {
        m_about = (*bones)[skin->rigid_bone()];
        return true;
    }
    if (!skinning_place(pose, skin->skin(), m_draw.vertex_count, m_skin))
        return false;
    m_draw.base_vertex = m_skin.base;
    return true;
}

void MeshCloud::Render(CBackend& cmd_list, float, bool)
{
    if (!count && !args)
        return;
    const auto bind = [&] {
        if (!m_skin.vertices)
        {
            cmd_list.set_Geometry(m_draw.geometry);
            return;
        }
        if (cmd_list.context_id == CHW::IMM_CTX_ID)
            skinning_flush();
        cmd_list.set_Format(&*m_draw.geometry->dcl);
        cmd_list.set_Vertices(m_skin.vertices, sizeof(SkinnedVertex));
        cmd_list.set_SecondStream(m_skin.history, skinning_history_stride());
        cmd_list.set_Indices(m_draw.geometry->ib);
    };
    if (!cmd_list.draws.reads_records())
    {
        for (u32 i = 0; place && i < count; ++i)
        {
            cmd_list.set_xform_world(Fmatrix().mul_43(place(i), m_about));
            bind();
            cmd_list.Render(gvk::PT_TRIANGLELIST, m_draw.base_vertex, 0, m_draw.vertex_count, m_draw.start_index, m_draw.primitive_count);
        }
        return;
    }
    cmd_list.set_xform_world(m_about);
    bind();
    const R_draws::Instances of(cmd_list.draws, instances);
    if (args)
        cmd_list.RenderIndirect(args, args_offset, 1);
    else
        cmd_list.RenderInstanced(gvk::PT_TRIANGLELIST, m_draw.base_vertex, 0, m_draw.vertex_count, m_draw.start_index, m_draw.primitive_count, count);
}
} // namespace xray::render
