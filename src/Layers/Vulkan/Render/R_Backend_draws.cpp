// Copyright (c) 2026 Grizzly
// Released under the MIT licence, see License.txt
#include "stdafx.h"

#include "LightTrack.h"

#include "Layers/Vulkan/Core/gvk_memory.h"

namespace xray::render
{
void R_draws::write(u32 draw)
{
    if (m_rows.empty())
        m_rows.resize(kMaxDraws * sizeof(DrawRecord) / sizeof(Fvector4));
    Fvector4* rows = &m_rows[draw * record_rows()];
    R_xforms& xforms = cmd_list.xforms;
    write_record_rows(reinterpret_cast<DrawPlace*>(rows)->wvp, xforms.m_wvp);
    if (!c_records)
        return;

    DrawRecord& record = *reinterpret_cast<DrawRecord*>(rows);
    xforms.update_motion();
    write_record_rows(record.wv, xforms.m_wv);
    write_record_rows(record.w, xforms.m_w);
    write_record_rows(record.wvp_nojit, xforms.m_wvp_nojit);
    write_record_rows(record.wvp_prev, xforms.m_wvp_prev);
    const float* cube = cmd_list.o_hemi_cube;
    record.material.set(cmd_list.o_hemi, cmd_list.o_sun, cmd_list.o_wet, cmd_list.pass_material);
    record.hemi_pos.set(
        cube[CROS_impl::CUBE_FACE_POS_X], cube[CROS_impl::CUBE_FACE_POS_Y], cube[CROS_impl::CUBE_FACE_POS_Z], 0.f);
    record.hemi_neg.set(
        cube[CROS_impl::CUBE_FACE_NEG_X], cube[CROS_impl::CUBE_FACE_NEG_Y], cube[CROS_impl::CUBE_FACE_NEG_Z], 0.f);
}

// step: the records from one draw of the call to the next.
bool R_draws::bind(u32 count, u32 step)
{
    const u32 stride = record_rows() * sizeof(Fvector4);
    const gvk::UploadSpan span =
        gvk::AllocateUpload(HW.get_context(cmd_list.context_id), u64(count) * stride, sizeof(Fvector4));
    if (!span.cpu)
        return false;
    memcpy(span.cpu, m_rows.data(), size_t(count) * stride);
    Ivector4 table;
    table.set(s32(u32(span.address)), s32(u32(span.address >> 32)), s32(step * stride), 0);
    cmd_list.set_c(c_records ? c_records : c_places, table);
    return true;
}

void R_draws::bind_instances()
{
    // da_draw_record.h, da_draw_instance: the view, the part of the model, the instances.
    struct View
    {
        Fvector4 vp[4], v[3], vp_nojit[4], vp_prev[4], part[3];
        u32 instances[4];
        Fvector4 pass;
    };
    const R_xforms& xforms = cmd_list.xforms;
    const gvk::UploadSpan span = gvk::AllocateUpload(HW.get_context(cmd_list.context_id), sizeof(View), sizeof(Fvector4));
    if (!span.cpu)
        return;
    View view;
    write_record_rows(view.vp, xforms.m_vp);
    write_record_rows(view.v, xforms.m_v);
    write_record_rows(view.vp_nojit, xforms.m_vp_nojit);
    write_record_rows(view.vp_prev, xforms.m_vp_prev);
    write_record_rows(view.part, xforms.m_w);
    const u32 instances[]{u32(m_instances->address), u32(m_instances->address >> 32), m_instances->stride, 0};
    std::memcpy(view.instances, instances, sizeof(instances));
    view.pass.set(cmd_list.pass_material, 0.f, 0.f, 0.f);
    std::memcpy(span.cpu, &view, sizeof(view));
    Ivector4 table;
    table.set(s32(u32(span.address)), s32(u32(span.address >> 32)), 0, 1);
    cmd_list.set_c(c_records ? c_records : c_places, table);
}

void R_draws::add(const gvk::DrawRange& range, u32 vertices, u32 triangles)
{
    if (m_count == kMaxDraws)
        send();
    if (records())
        write(m_count);
    m_ranges[m_count++] = range;
    m_vertices += vertices;
    m_triangles += triangles;
    if (!m_held)
        send();
}

void R_draws::send()
{
    const u32 count = std::exchange(m_count, 0);
    const u32 vertices = std::exchange(m_vertices, 0);
    const u32 triangles = std::exchange(m_triangles, 0);
    if (!records() || bind(count, 1))
        cmd_list.RenderRanges(m_ranges, count, vertices, triangles);
}
} // namespace xray::render
