#include "stdafx.h"

#include "Layers/Vulkan/Render/du_cone.h"

namespace xray::render
{
void CRenderTarget::accum_spot_geom_create()
{
    // Vertices
    {
        constexpr size_t vCount = DU_CONE_NUMVERTEX;
        constexpr size_t vSize = 3 * 4;

        g_accum_spot_vb.Create(vCount * vSize);
        u8* pData = static_cast<u8*>(g_accum_spot_vb.Map());
        CopyMemory(pData, du_cone_vertices, vCount * vSize);
        g_accum_spot_vb.Unmap(true); // upload vertex data
    }

    // Indices
    {
        constexpr size_t iCount = DU_CONE_NUMFACES * 3;

        g_accum_spot_ib.Create(iCount * 2);
        u8* pData = static_cast<u8*>(g_accum_spot_ib.Map());
        CopyMemory(pData, du_cone_faces, iCount * 2);
        g_accum_spot_ib.Unmap(true); // upload index data
    }
}

void CRenderTarget::accum_spot_geom_destroy()
{
#ifdef DEBUG
    _SHOW_REF("g_accum_spot_ib", &g_accum_spot_ib);
#endif
    g_accum_spot_ib.Release();

#ifdef DEBUG
    _SHOW_REF("g_accum_spot_vb", &g_accum_spot_vb);
#endif
    g_accum_spot_vb.Release();
}
} // namespace xray::render
