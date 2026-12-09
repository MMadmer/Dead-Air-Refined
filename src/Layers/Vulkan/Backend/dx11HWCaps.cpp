#include "stdafx.h"
#pragma hdrstop

#include "Layers/Vulkan/Render/HWCaps.h"
#include "dx11HW.h"

#if !defined(_EDITOR)
#include <nvapi.h>
#endif

namespace xray::render::RENDER_NAMESPACE
{
namespace
{
#if !defined(_EDITOR)
u32 GetNVGpuNum()
{
    NvLogicalGpuHandle logicalGPUs[NVAPI_MAX_LOGICAL_GPUS];
    NvU32 logicalGPUCount;
    NvPhysicalGpuHandle physicalGPUs[NVAPI_MAX_PHYSICAL_GPUS];
    NvU32 physicalGPUCount;

    //	int result = NVAPI_OK;

    int iGpuNum = 0;

    NvAPI_Status status;
    status = NvAPI_Initialize();

    if (status != NVAPI_OK)
    {
        Msg("* NVAPI is missing.");
        return iGpuNum;
    }

    // enumerate logical gpus
    status = NvAPI_EnumLogicalGPUs(logicalGPUs, &logicalGPUCount);
    if (status != NVAPI_OK)
    {
        Msg("* NvAPI_EnumLogicalGPUs failed!");
        return iGpuNum;
        // error
    }

    // enumerate physical gpus
    status = NvAPI_EnumPhysicalGPUs(physicalGPUs, &physicalGPUCount);
    if (status != NVAPI_OK)
    {
        Msg("* NvAPI_EnumPhysicalGPUs failed!");
        return iGpuNum;
        // error
    }

    Msg("* NVidia MGPU: Logical(%d), Physical(%d)", physicalGPUCount, logicalGPUCount);

    //	Assume that we are running on logical GPU with most physical GPUs connected.
    for (u32 i = 0; i < logicalGPUCount; ++i)
    {
        status = NvAPI_GetPhysicalGPUsFromLogicalGPU(logicalGPUs[i], physicalGPUs, &physicalGPUCount);
        if (status == NVAPI_OK)
            iGpuNum = _max(iGpuNum, physicalGPUCount);
    }

    if (iGpuNum > 1)
        Msg("* NVidia MGPU: %d-Way SLI detected.", iGpuNum);

    return iGpuNum;
}

u32 GetATIGpuNum()
{
    // AGS counts CrossFire GPUs through a temporary Direct3D 11 device; Direct3D 12 and Vulkan have no CrossFire AFR.
    return 1;
}

u32 GetGpuNum()
{
    u32 res = GetNVGpuNum();
    res = _max(res, GetATIGpuNum());
    res = _max(res, 1);
    res = _min(res, CHWCaps::MAX_GPUS);

    if (res == 0)
    {
        Log("! Cannot find graphic adapter. Assuming that you have one...");
        res = 1;
    }

    Msg("* Starting rendering as %d-GPU.", res);

    return res;
}
#else
u32 GetGpuNum() { return 1; }
#endif
}

void CHWCaps::Update()
{
    // ***************** GEOMETRY
    switch (HW.FeatureLevel)
    {
    case gvk::FEATURE_LEVEL_10_0:
        geometry_profile = "vs_4_0";
        geometry_major = 4;
        geometry_minor = 0;
        break;
    case gvk::FEATURE_LEVEL_10_1:
        geometry_profile = "vs_4_1";
        geometry_major = 4;
        geometry_minor = 1;
        break;
    case gvk::FEATURE_LEVEL_11_0:
    case gvk::FEATURE_LEVEL_11_1:
#ifdef HAS_DX11_3
    case gvk::FEATURE_LEVEL_12_0:
    case gvk::FEATURE_LEVEL_12_1:
#endif
        geometry_profile = "vs_5_0";
        geometry_major = 5;
        geometry_minor = 0;
        break;
    default: NODEFAULT;
    }
    geometry.bSoftware = FALSE;
    geometry.bPointSprites = FALSE;
    geometry.bNPatches = FALSE;
    u32 cnt = 256;
    clamp<u32>(cnt, 0, 256);
    geometry.dwRegisters = cnt;
    geometry.dwInstructions = 256;
    geometry.dwClipPlanes = _min(6, 15);
    geometry.bVTF = TRUE;

    // ***************** PIXEL processing
    switch (HW.FeatureLevel)
    {
    case gvk::FEATURE_LEVEL_10_0:
        raster_profile = "ps_4_0";
        raster_major = 4;
        raster_minor = 0;
        break;
    case gvk::FEATURE_LEVEL_10_1:
        raster_profile = "ps_4_1";
        raster_major = 4;
        raster_minor = 1;
        break;
    case gvk::FEATURE_LEVEL_11_0:
    case gvk::FEATURE_LEVEL_11_1:
#ifdef HAS_DX11_3
    case gvk::FEATURE_LEVEL_12_0:
    case gvk::FEATURE_LEVEL_12_1:
#endif
        raster_profile = "ps_5_0";
        raster_major = 5;
        raster_minor = 0;
        break;
    default: NODEFAULT;
    }
    // XXX: review this
    raster.dwStages = 15; // Previuos value is 16, but it's out of bounds
    raster.bNonPow2 = TRUE;
    raster.bCubemap = TRUE;
    raster.dwMRT_count = 4;
    // raster.b_MRT_mixdepth		= FALSE;
    raster.b_MRT_mixdepth = TRUE;
    raster.dwInstructions = 256;
    //	TODO: DX11: Find a way to detect cache size
    geometry.dwVertexCache = 24;

    // ***************** Info
    Msg("* GPU shading: vs(%x/%d.%d/%d), ps(%x/%d.%d/%d)", 0, geometry_major, geometry_minor,
        CAP_VERSION(geometry_major, geometry_minor), 0, raster_major, raster_minor,
        CAP_VERSION(raster_major, raster_minor));
    // *******1********** Vertex cache
    Msg("* GPU vertex cache: %s, %d", "unrecognized", u32(geometry.dwVertexCache));

    //
    bTableFog = FALSE; // BOOL	(caps.RasterCaps&gvk::PRASTERCAPS_FOGTABLE);

    // Detect if stencil available
    bStencil = TRUE;

    // Scissoring
    bScissor = TRUE;

    // Stencil relative caps
    soInc = gvk::LEGACY_STENCILOP_INCRSAT;
    soDec = gvk::LEGACY_STENCILOP_DECRSAT;
    dwMaxStencilValue = (1 << 8) - 1;

    // FFP lights
    max_ffp_lights = 0;

    // DEV INFO

    iGPUNum = GetGpuNum();
}
} // namespace xray::render::RENDER_NAMESPACE
