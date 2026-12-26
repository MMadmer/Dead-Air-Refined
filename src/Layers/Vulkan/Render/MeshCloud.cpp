// Copyright (c) 2026 Grizzly
// Released under the MIT licence, see License.txt
#include "stdafx.h"
#pragma hdrstop

#include "MeshCloud.h"
#include "FSkinned.h"
#include "FVisual.h"

namespace xray::render
{
bool mesh_window(dxRender_Visual& part, VisualDraw& draw)
{
    const auto whole = [&](const Fvisual& of) {
        draw = {of.rm_geom._get(), of.vBase, of.vCount, of.iBase, of.dwPrimitives};
        return bool(of.rm_geom);
    };
    const auto finest = [&](const FProgressive& of) {
        const FSlideWindow& window = of.windows().sw[0];
        draw = {of.rm_geom._get(), of.vBase, window.num_verts, of.iBase + window.offset, window.num_tris};
        return bool(of.rm_geom);
    };
    switch (part.Type)
    {
    case MT_NORMAL: return whole(static_cast<Fvisual&>(part));
    case MT_PROGRESSIVE: return finest(static_cast<FProgressive&>(part));
    case MT_SKELETON_GEOMDEF_ST: return whole(static_cast<CSkeletonX_ST&>(part));
    case MT_SKELETON_GEOMDEF_PM: return finest(static_cast<CSkeletonX_PM&>(part));
    default: return false;
    }
}

void MeshCloud::show(dxRender_Visual& part)
{
    m_part = &part;
    shader = part.shader;
}

void MeshCloud::Render(CBackend& cmd_list, const float lod, const bool use_fast_geo)
{
    if (!count && !args)
        return;
    VisualDraw draw;
    CSkeletonX* const skin = skeleton_part(m_part);
    if (!cmd_list.draws.reads_records() || (skin && !skin->rigid()) || !mesh_window(*m_part, draw))
    {
        for (u32 i = 0; place && i < count; ++i)
        {
            cmd_list.set_xform_world(place(i));
            m_part->Render(cmd_list, lod, use_fast_geo);
        }
        return;
    }
    cmd_list.set_xform_world(skin ? skin->rigid_place() : Fidentity);
    cmd_list.set_Geometry(draw.geometry);
    const R_draws::Instances of(cmd_list.draws, instances);
    if (args)
        cmd_list.RenderIndirect(args, args_offset, 1);
    else
        cmd_list.RenderInstanced(gvk::PT_TRIANGLELIST, draw.base_vertex, 0, draw.vertex_count, draw.start_index, draw.primitive_count, count);
}
} // namespace xray::render
