#include "stdafx.h"

namespace xray::render
{
void CRenderTarget::phase_smap_direct(CBackend& cmd_list, light *L, u32 sub_phase)
{
    rt_smap_depth->set_slice_write(cmd_list.context_id, sub_phase);
    cmd_list.set_pass_targets(
        rt_smap_surf,
        nullptr,
        nullptr,
        rt_smap_depth
    );
    cmd_list.ClearZB(rt_smap_depth, 1.0f);

    // Stencil	- disable
    cmd_list.set_Stencil(FALSE);
}

void CRenderTarget::phase_smap_ortho(CBackend& cmd_list, const ref_rt& map, const Fmatrix& combine)
{
    u_setrt(cmd_list, nullptr, nullptr, nullptr, map);
    cmd_list.SetViewport({0, 0, map->dwWidth, map->dwHeight, 0.0, 1.0});
    cmd_list.set_Stencil(FALSE);
    cmd_list.set_xform_world(Fidentity);
    cmd_list.set_xform_view(Fidentity);
    cmd_list.set_xform_project(combine);
}

void CRenderTarget::phase_smap_direct_tsh(CBackend& cmd_list, light *L, u32 sub_phase)
{
    VERIFY(RImplementation.o.Tshadows);
    cmd_list.set_ColorWriteEnable();
    //	Prepare viewport for shadow map rendering
    RImplementation.rmNormal(cmd_list);
    cmd_list.ClearRT(cmd_list.get_RT(), { 1.0f, 1.0f, 1.0f, 1.0f }); // color_rgba(127, 127, 12, 12);
}
} // namespace xray::render
