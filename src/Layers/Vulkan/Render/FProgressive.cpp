// FProgressive.cpp: implementation of the FProgressive class.
//
//////////////////////////////////////////////////////////////////////

#include "stdafx.h"
#pragma hdrstop

#include "xrCore/FMesh.hpp"
#include "FProgressive.h"

namespace xray::render
{
//////////////////////////////////////////////////////////////////////
// Construction/Destruction
//////////////////////////////////////////////////////////////////////

FProgressive::FProgressive() : Fvisual()
{
    xSWI = nullptr;
    last_lod = 0;
}

FProgressive::~FProgressive() {}
void FProgressive::Release()
{
    Fvisual::Release();
    xr_free(nSWI.sw);
    if (xSWI)
    {
        xr_free(xSWI->sw);
        xr_delete(xSWI);
    }
}

// The levels of detail of a mesh, each a window in its indices. A mesh of its own keeps every window inside them.
static void read_windows(FSlideWindowItem& windows, IReader* data, u32 indices, u32 vertices, bool own)
{
    if (data)
    {
        for (u32& reserved : windows.reserved)
            reserved = data->r_u32();
        const u32 count = data->r_u32();
        windows.count = data->whole(count, sizeof(FSlideWindow));
    }
    VERIFY(!windows.sw);
    if (!windows.count)
    {
        windows.count = 1;
        windows.sw = xr_alloc<FSlideWindow>(1);
        windows.sw[0] = {0, u16(std::min(indices / 3, 0xffffu)), u16(std::min(vertices, 0xffffu))};
        return;
    }
    windows.sw = xr_alloc<FSlideWindow>(windows.count);
    data->r(windows.sw, windows.count * sizeof(FSlideWindow));
    if (!own)
        return;
    for (FSlideWindow& window : std::span(windows.sw, windows.count))
    {
        window.offset = std::min(window.offset, indices);
        window.num_tris = u16(std::min<u32>(window.num_tris, (indices - window.offset) / 3));
    }
}

void FProgressive::Load(const char* N, IReader* data, u32 dwFlags)
{
    Fvisual::Load(N, data, dwFlags);

    // normal SWI
    const auto close = [](IReader* chunk) { chunk->close(); };
    using Chunk = std::unique_ptr<IReader, decltype(close)>;
    read_windows(nSWI, Chunk(data->open_chunk(OGF_SWIDATA)).get(), iCount, vCount, data->find_chunk(OGF_INDICES));

// fast
    if (m_fast)
    {
        const Chunk fast(data->open_chunk(OGF_FASTPATH));
        xSWI = xr_new<FSlideWindowItem>();
        read_windows(*xSWI, Chunk(fast->open_chunk(OGF_SWIDATA)).get(), m_fast->iCount, m_fast->vCount, false);
    }
}

void FProgressive::Render(CBackend& cmd_list, float LOD, bool use_fast_geo)
{
    // same rule as Fvisual::Render - the stripped format only feeds a position-only shader
    if (m_fast && use_fast_geo && cmd_list.vs_position_only())
    {
        int lod_id = iFloor((1.f - clampr(LOD, 0.f, 1.f)) * float(xSWI->count - 1) + 0.5f);
        VERIFY(lod_id >= 0 && lod_id < int(xSWI->count));
        const FSlideWindow& SW = xSWI->sw[lod_id];
        cmd_list.set_Geometry(m_fast->rm_geom);
        cmd_list.Render(gvk::PT_TRIANGLELIST, m_fast->vBase, 0, SW.num_verts, m_fast->iBase + SW.offset, SW.num_tris);
        cmd_list.stat.r.s_static.add(SW.num_verts);
    }
    else
    {
        int lod_id = last_lod;
        if (LOD >= 0.f)
        {
            clamp(LOD, 0.f, 1.f);
            lod_id = iFloor((1.f - LOD) * float(nSWI.count - 1) + 0.5f);
            last_lod = lod_id;
        }
        VERIFY(lod_id >= 0 && lod_id < int(nSWI.count));
        const FSlideWindow& SW = nSWI.sw[lod_id];
        cmd_list.set_Geometry(rm_geom);
        cmd_list.Render(gvk::PT_TRIANGLELIST, vBase, 0, SW.num_verts, iBase + SW.offset, SW.num_tris);
        cmd_list.stat.r.s_static.add(SW.num_verts);
    }
}

void FProgressive::KeepOneWindow(u16 tris, u16 verts)
{
    xr_free(nSWI.sw);
    nSWI.count = 1;
    nSWI.sw = xr_alloc<FSlideWindow>(1);
    nSWI.sw[0] = {0, tris, verts};
    if (xSWI)
    {
        xr_free(xSWI->sw);
        xr_delete(xSWI);
    }
    xr_delete(m_fast);
    last_lod = 0;
}

#define PCOPY(a) a = pFrom->a
void FProgressive::Copy(dxRender_Visual* pSrc)
{
    Fvisual::Copy(pSrc);
    FProgressive* pFrom = (FProgressive*)pSrc;
    PCOPY(nSWI);
    PCOPY(xSWI);
}
} // namespace xray::render
